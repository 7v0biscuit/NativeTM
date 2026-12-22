// The window around the XMB menu: input from keyboard, mouse and gamepads,
// the clock, the file dialog, and the slow work (building a game, checking
// the compiler) done on a worker thread so the menu keeps moving.
#include "launcher_app.h"
#include "preview.h"
#include "share.h"
#include "imported.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>

#include "canvas.h"
#include "model.h"
#include "menu_pacer.h"
#include "pointer.h"
#include "scene.h"
#include "text.h"

namespace fs = std::filesystem;
using namespace nativetm::launcher;

namespace {

std::string read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

bool write_file(const fs::path& p, const std::string& text) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    const fs::path tmp = p.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!(f << text)) return false;
    }
    fs::rename(tmp, p, ec);
    if (ec) {
        fs::remove(p, ec);
        fs::rename(tmp, p, ec);
    }
    return !ec;
}

std::string file_url(const fs::path& p) {
    std::string s = fs::absolute(p).generic_string();
    std::string out = "file://";
    if (!s.empty() && s[0] != '/') out += '/';  // C:/...
    for (unsigned char ch : s) {
        if (std::isalnum(ch) || std::strchr("/-_.~:", ch)) {
            out += char(ch);
        } else {
            char buf[4];
            std::snprintf(buf, sizeof buf, "%%%02X", ch);
            out += buf;
        }
    }
    return out;
}

// Work done off the main thread, with a line of progress the menu can show.
class Worker {
public:
    ~Worker() { join(); }
    bool busy() const { return running_.load(); }
    void start(std::function<bool(std::string& err)> job, std::function<void(bool ok, const std::string& err)> done) {
        join();
        running_ = true;
        finished_ = false;
        done_ = std::move(done);
        thread_ = std::thread([this, job = std::move(job)] {
            std::string err;
            const bool ok = job(err);
            std::lock_guard<std::mutex> lock(mutex_);
            ok_ = ok;
            err_ = err;
            finished_ = true;
        });
    }
    // Runs the done callback on the calling thread once the job has finished.
    void poll() {
        bool fin;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            fin = finished_;
        }
        if (!fin) return;
        join();
        finished_ = false;
        running_ = false;
        auto done = std::move(done_);
        done_ = nullptr;
        if (done) done(ok_, err_);
    }
    void set_status(const std::string& s) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = s;
    }
    std::string status() {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_;
    }
    void join() {
        if (thread_.joinable()) thread_.join();
    }

private:
    std::thread thread_;
    std::mutex mutex_;
    std::atomic<bool> running_{false};
    bool finished_ = false, ok_ = false;
    std::string err_, status_;
    std::function<void(bool, const std::string&)> done_;
};

// The file dialog answers on another thread on some systems.
struct DialogResult {
    std::mutex mutex;
    bool ready = false, open = false;
    std::string path;
    int target = -1;  // the game slot it was opened for, or -1
};

const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char* kDays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

void format_clock(SceneState& st, bool twelve_hour) {
    SDL_Time now = 0;
    SDL_DateTime dt{};
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &dt, true)) return;
    char buf[32];
    if (twelve_hour) {
        int h = dt.hour % 12;
        if (h == 0) h = 12;
        std::snprintf(buf, sizeof buf, "%d:%02d %s", h, dt.minute, dt.hour < 12 ? "AM" : "PM");
    } else {
        std::snprintf(buf, sizeof buf, "%02d:%02d", dt.hour, dt.minute);
    }
    st.clock = buf;
    // The date reads the way people say it: "Tuesday evening, 15 Dec".
    const char* part = dt.hour < 5 ? "night" : dt.hour < 12 ? "morning" : dt.hour < 17 ? "afternoon"
                       : dt.hour < 22 ? "evening" : "night";
    std::snprintf(buf, sizeof buf, "%s %s, %d %s", kDays[std::clamp(dt.day_of_week, 0, 6)], part, dt.day,
                  kMonths[std::clamp(dt.month - 1, 0, 11)]);
    st.date = buf;
    st.hour = float(dt.hour) + float(dt.minute) / 60.f;
}

}  // namespace

int run_launcher(const LauncherHost& host) {
    if (!SDL_WasInit(SDL_INIT_VIDEO) && !SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "[nativetm] the menu cannot open a window: %s\n", SDL_GetError());
        return -1;
    }
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);

    Fonts fonts;
    if (!fonts.load_embedded()) {
        std::fprintf(stderr, "[nativetm] the menu's fonts did not load\n");
        return -1;
    }

    Model model(host.windows);
    const fs::path ini = host.data_dir / "launcher.ini";
    const bool first_run = !fs::exists(ini);
    model.load(read_file(ini));
    model.set_version(host.version);
    auto check_discs = [&] {
        for (GameSlot& g : model.games()) {
            std::error_code ec;
            g.disc_found = !g.disc.empty() && fs::is_regular_file(g.disc, ec);
        }
    };
    // Before the menu, NativeTM remembered only the disc played last.
    if (first_run && !host.last_disc.empty() && fs::exists(host.last_disc)) {
        std::string err;
        const int g = model.game_for_boot(fs::path(host.identify(host.last_disc, err)).filename().string());
        if (g >= 0) model.games()[size_t(g)].disc = host.last_disc;
    }
    check_discs();
    // Each game's two memory cards: how many exist and when one last changed.
    auto check_cards = [&] {
        for (GameSlot& g : model.games()) {
            g.cards = 0;
            g.saved_at = 0;
            for (int slot = 1; slot <= 2; ++slot) {
                const fs::path card = host.data_dir / "memcards" / (std::string(g.id) + "-card" + std::to_string(slot) + ".mcd");
                std::error_code ec;
                if (!fs::is_regular_file(card, ec)) continue;
                ++g.cards;
                const auto t = fs::last_write_time(card, ec);
                if (ec) continue;
                const auto sys = std::chrono::time_point_cast<std::chrono::seconds>(
                    t - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
                g.saved_at = std::max<long long>(g.saved_at, sys.time_since_epoch().count());
            }
        }
    };
    check_cards();
    model.set_now(static_cast<long long>(std::time(nullptr)));
    // Open on the game played last, the way a console remembers its place.
    model.select_recent();
    auto save = [&] {
        if (!write_file(ini, model.save()))
            std::fprintf(stderr, "[nativetm] could not save %s\n", ini.string().c_str());
        model.clear_dirty();
    };

    SDL_Window* window = SDL_CreateWindow("NativeTM", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
    if (!window) {
        std::fprintf(stderr, "[nativetm] the menu cannot open a window: %s\n", SDL_GetError());
        return -1;
    }
    SDL_SetWindowMinimumSize(window, 640, 360);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        std::fprintf(stderr, "[nativetm] the menu cannot open a window: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        return -1;
    }
    SDL_SetRenderVSync(renderer, 1);
    // Open where the window was left last time, if that spot is still on a
    // screen that is plugged in.
    Model::WindowPlace place = model.window_place();
    if (place.known) {
        bool on_screen = false;
        int n = 0;
        if (SDL_DisplayID* ids = SDL_GetDisplays(&n)) {
            for (int i = 0; i < n; ++i) {
                SDL_Rect b;
                if (!SDL_GetDisplayBounds(ids[i], &b)) continue;
                const int cx = place.x + std::min(place.w, 200) / 2, cy = place.y + 20;
                if (cx >= b.x && cx < b.x + b.w && cy >= b.y && cy < b.y + b.h) on_screen = true;
            }
            SDL_free(ids);
        }
        SDL_SetWindowSize(window, place.w, place.h);
        if (on_screen) SDL_SetWindowPosition(window, place.x, place.y);
        if (place.full) SDL_SetWindowFullscreen(window, true);
    }
    // Keeps the window's size and spot while it is neither full screen nor
    // maximised, so going back to a window returns to the same place.
    auto note_place = [&] {
        const SDL_WindowFlags f = SDL_GetWindowFlags(window);
        place.full = (f & SDL_WINDOW_FULLSCREEN) != 0;
        if (f & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) return;
        int x = 0, y = 0, w = 0, h = 0;
        if (!SDL_GetWindowPosition(window, &x, &y) || !SDL_GetWindowSize(window, &w, &h)) return;
        place.x = x;
        place.y = y;
        place.w = w;
        place.h = h;
    };
    SDL_ShowWindow(window);
    note_place();

    Scene scene(fonts);
    Canvas canvas;
    SDL_Texture* texture = nullptr;
    int tex_w = 0, tex_h = 0;
    std::vector<SDL_Gamepad*> pads;

    SDL_DateFormat date_format;
    SDL_TimeFormat time_format = SDL_TIME_FORMAT_24HR;
    SDL_GetDateTimeLocalePreferences(&date_format, &time_format);
    const bool twelve_hour = time_format == SDL_TIME_FORMAT_12HR;

    SceneState st;
    Worker worker;
    DialogResult dialog;
    double status_until = 0;
    bool running = true, play_ready = false;
    int playing = -1;           // the game being got ready or played
    double launch_at = -1;      // when the fade into the game started
    double drop_seen = -10;     // when a dragged file last moved over the window
    int exit_code = 0;
    bool restart_after = false;
    std::optional<nativetm::launcher::update::Release> update_found;
    const Uint64 start = SDL_GetTicksNS();
    Uint64 last = start;

    // What an online command prints, gathered on the worker thread.
    struct OnlineFeed {
        std::mutex mutex;
        std::vector<std::string> lines, lobby;
        std::string error;
        bool lobby_changed = false;
    };
    auto feed = std::make_shared<OnlineFeed>();
    std::vector<bool> ranked_open;
    for (const GameSlot& g : model.games()) ranked_open.push_back(host.ranked_open && host.ranked_open(g.id));
    std::string online_summary, lobby_title;
    auto refresh_online = [&] {
        OnlineState o;
        o.available = host.online_available;
        o.signed_in = o.available && host.online_signed_in && host.online_signed_in();
        o.summary = o.signed_in ? online_summary : std::string();
        o.ranked_open = ranked_open;
        model.set_online(o);
    };
    refresh_online();

    // The Vehicles page. Everything is read on its own thread; a change to the
    // stats file or a replaced model or texture is picked up while it shows.
    namespace veh = nativetm::vehicles;
    struct GarageLoad {
        int game = -1, vehicle = -1;
        std::string stamp, error;
        veh::Vehicle model;
        std::vector<veh::GarageStat> stats;
        std::vector<veh::Page> bios;
        std::vector<veh::Sound> sounds;
        std::vector<veh::Import> imports;  // the first rows, before the game's own vehicles
        veh::GarageVehicle which;          // the one shown, and the game it is from
        std::string from;
        Garage list;
    };
    Worker garage_worker;
    std::shared_ptr<GarageLoad> garage;
    VehicleCard card;
    veh::Image picture;
    std::map<int, std::vector<veh::NamedNumber>> numbers;  // per game, read once
    double garage_checked = -10, garage_since = 0, garage_drawn = 0;
    int bio_page = 0;  // 0: the vehicle, then its pages
    int number_edits = 0, sound_at = 0;
    SDL_AudioStream* speaker = nullptr;
    // A bio stays up until it is put away: Select turns the page, Back closes it.
    auto key = [&](Input in) -> Request {
        if (bio_page > 0 && model.category() == Model::kMods && model.panel() == Model::Panel::none && garage) {
            if (in == Input::confirm) return {Action::vehicle_bio, 0};
            if (in == Input::back) {
                bio_page = 0;
                return {};
            }
        }
        return model.input(in);
    };
    auto stats_path = [&](int g) { return host.data_dir / "mods" / model.games()[size_t(g)].id / "stats.toml"; };
    auto imports_path = [&](int g) { return stats_path(g).parent_path() / "imports.txt"; };
    auto read_imports = [&](int g) {
        if (!veh::takes_imports(model.games()[size_t(g)].id)) return std::vector<veh::Import>{};
        std::ifstream in(imports_path(g), std::ios::binary);
        return veh::parse_imports(std::string{std::istreambuf_iterator<char>(in), {}});
    };
    auto game_named = [&](const std::string& id) {
        for (size_t i = 0; i < model.games().size(); ++i)
            if (model.games()[i].id == id) return int(i);
        return -1;
    };
    // The game that takes vehicles from the others.
    auto import_game = [&] {
        for (size_t i = 0; i < model.games().size(); ++i)
            if (veh::takes_imports(model.games()[i].id)) return int(i);
        return -1;
    };
    // The files that replace the disc's, or the code mods.
    auto mods_in = [&](int g, bool files) {
        std::vector<std::string> out;
        const fs::path dir = files ? stats_path(g).parent_path() / "files" : stats_path(g).parent_path();
        std::error_code ec;
        fs::recursive_directory_iterator it(dir, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            if (!files && it->is_directory(ec)) it.disable_recursion_pending();
            else if (it->is_regular_file(ec) && (files || it->path().extension() == ".c"))
                out.push_back(it->path().lexically_relative(dir).generic_string());
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    auto stamp_of = [&](int g, int vehicle) {
        const std::vector<veh::GarageVehicle> all = veh::garage_vehicles(model.games()[size_t(g)].id);
        std::string s = model.games()[size_t(g)].disc;
        std::vector<fs::path> watch{stats_path(g), imports_path(g)};
        const std::vector<veh::Import> imports = read_imports(g);
        for (const veh::Import& i : imports)
            if (const int from = game_named(i.game); from >= 0) s += "|" + model.games()[size_t(from)].disc;
        vehicle -= int(imports.size());
        if (vehicle >= 0 && vehicle < int(all.size())) {
            const fs::path files = host.data_dir / "mods" / model.games()[size_t(g)].id / "files";
            watch.push_back(files / all[size_t(vehicle)].model);
            watch.push_back(files / all[size_t(vehicle)].textures);
            for (const std::string& bio : all[size_t(vehicle)].bios) watch.push_back(files / bio);
        }
        for (const fs::path& p : watch) {
            std::error_code ec;
            const auto t = fs::last_write_time(p, ec);
            s += "|" + (ec ? std::string("-") : std::to_string(static_cast<long long>(t.time_since_epoch().count())));
        }
        for (const std::string& f : mods_in(g, true)) s += "|" + f;
        for (const std::string& f : mods_in(g, false)) s += "|" + f;
        return s;
    };
    auto update_garage = [&](double dt) {
        garage_worker.poll();
        st.vehicle = nullptr;
        if (model.category() != Model::kMods) return;
        const int g = model.garage_game(), v = model.garage_vehicle();
        if (g < 0 || !host.stat_numbers || !host.vehicle_file) return;
        const bool other = !garage || garage->game != g || (v >= 0 && garage->vehicle != v);
        if (!garage_worker.busy() && (other || st.time - garage_checked > 0.5)) {
            garage_checked = st.time;
            const std::string stamp = stamp_of(g, v);
            if (other || (garage && stamp != garage->stamp)) {
                auto next = std::make_shared<GarageLoad>();
                next->game = g;
                next->vehicle = v;
                next->stamp = stamp;
                const std::string id = model.games()[size_t(g)].id, disc = model.games()[size_t(g)].disc;
                const fs::path stats_file = stats_path(g);
                next->list.files = mods_in(g, true);
                next->list.code = mods_in(g, false);
                next->imports = read_imports(g);
                next->list.imports = veh::takes_imports(id);
                if (const int to = import_game(); to >= 0 && to != g) next->list.imports_to = model.games()[size_t(to)].title;
                struct Source {
                    std::string title, disc;
                };
                std::vector<Source> sources;
                for (const veh::Import& i : next->imports) {
                    const int from = game_named(i.game);
                    sources.push_back({from < 0 ? i.game : model.games()[size_t(from)].title, from < 0 ? "" : model.games()[size_t(from)].disc});
                }
                auto known = std::make_shared<std::vector<veh::NamedNumber>>();
                if (numbers.count(g)) *known = numbers[g];
                garage_worker.start(
                    [&host, next, known, id, disc, stats_file, sources](std::string&) {
                        if (known->empty()) *known = host.stat_numbers(id, disc);
                        std::ifstream in(stats_file, std::ios::binary);
                        const std::string text{std::istreambuf_iterator<char>(in), {}};
                        const std::vector<veh::GarageVehicle> all = veh::garage_vehicles(id);
                        next->list.game = next->game;
                        next->list.numbers_changed = veh::changed_numbers(*known, text);
                        const int brought = int(next->imports.size());
                        for (const veh::Special& s : veh::import_specials()) next->list.specials.push_back(s.name);
                        std::map<std::string, std::vector<veh::NamedNumber>> others;  // the games they came from
                        for (int i = 0; i < brought; ++i) {
                            const veh::Import& from = next->imports[size_t(i)];
                            for (const veh::GarageVehicle& c : veh::garage_vehicles(from.game)) {
                                if (c.id != from.vehicle) continue;
                                GarageRow row{c.name, 0, !c.bios.empty(), 0, !c.sounds.empty(), sources[size_t(i)].title, int(from.driver)};
                                if (const veh::Special* s = veh::special_of(from)) row.special = s->name, row.special_chosen = !from.special.empty();
                                next->list.rows.push_back(row);
                                if (!others.count(from.game)) others[from.game] = host.stat_numbers(from.game, sources[size_t(i)].disc);
                                const std::vector<veh::GarageStat> stats = veh::imported_stats(from, others[from.game], *known);
                                for (const veh::GarageStat& s : stats) next->list.rows.back().changed += s.changed(), ++next->list.rows.back().numbers;
                                if (next->vehicle == i) next->stats = stats;
                                if (next->vehicle == i) next->which = c, next->from = from.game;
                            }
                        }
                        for (const veh::GarageVehicle& c : all) {
                            GarageRow row{c.name, 0, !c.bios.empty(), 0, !c.sounds.empty(), "", 0};
                            for (const veh::GarageStat& s : veh::garage_stats(c.id, *known, text)) row.changed += s.changed(), ++row.numbers;
                            next->list.rows.push_back(row);
                        }
                        if (next->vehicle < 0 || next->vehicle >= brought + int(all.size())) return true;
                        if (next->vehicle >= brought) {
                            next->which = all[size_t(next->vehicle - brought)];
                            next->from = id;
                            next->stats = veh::garage_stats(next->which.id, *known, text);
                        }
                        const veh::GarageVehicle& c = next->which;
                        const std::string from_disc = next->vehicle < brought ? sources[size_t(next->vehicle)].disc : disc;
                        const auto read = [&](const std::string& path, std::vector<uint8_t>& out) {
                            return !from_disc.empty() && host.vehicle_file(next->from, from_disc, path, out);
                        };
                        veh::load_garage_car(c, read, next->model, next->error);
                        next->sounds = veh::garage_sounds(c, read);
                        for (const std::string& path : c.bios) {
                            std::vector<uint8_t> bytes;
                            veh::Page page;
                            if (read(path, bytes) && veh::read_page(bytes, page)) next->bios.push_back(std::move(page));
                        }
                        return true;
                    },
                    [&, next, known, g, edits = number_edits](bool, const std::string&) {
                        numbers[g] = *known;
                        if (edits != number_edits) {  // changed meanwhile: read again
                            garage_checked = -10;
                            return;
                        }
                        if (!garage || garage->vehicle != next->vehicle || garage->game != next->game) {
                            garage_since = 0;
                            bio_page = 0;
                            sound_at = 0;
                        }
                        garage = next;
                        model.set_garage(next->list);
                    });
            }
        }
        if (!garage || garage->game != g || v < 0 || garage->vehicle != v) return;
        garage_since += dt;
        card = VehicleCard{};
        card.game = std::max(0, game_named(garage->from.empty() ? model.games()[size_t(g)].id : garage->from));
        card.name = garage->list.rows[size_t(v)].name;
        card.note = garage->error.empty() ? "" : "No picture: " + garage->error;
        for (const veh::GarageStat& s : garage->stats)
            card.stats.push_back({s.label, s.changed() ? std::to_string(s.original) + " \xE2\x86\x92 " + std::to_string(s.value)
                                                       : std::to_string(s.value),
                                  s.share, s.changed()});
        if (bio_page > 0 && bio_page <= int(garage->bios.size())) {
            const veh::Page& page = garage->bios[size_t(bio_page - 1)];
            card.page = true;
            card.width = page.width;
            card.height = page.height;
            card.pixels = page.pixels;
        } else if (garage->error.empty()) {
            veh::PreviewView view;
            const float t = model.reduce_motion() ? 0.f : float(garage_since);
            view.turn = 2.4f + t * 0.7f;
            view.wheels = t * 4.f;
            veh::draw_preview(garage->model, view, std::max(160, tex_h * 5 / 12), std::max(160, tex_h * 5 / 12), picture);
            card.width = picture.width;
            card.height = picture.height;
            card.pixels = picture.pixels;
        }
        st.vehicle = &card;
    };

    auto set_status = [&](const std::string& text, bool error, double secs) {
        st.status = text;
        st.error = error;
        status_until = secs > 0 ? st.time + secs : 1e30;
    };
    auto save_imports = [&](int g, const std::vector<veh::Import>& list) {
        std::error_code ec;
        fs::create_directories(imports_path(g).parent_path(), ec);
        const bool ok = write_file(imports_path(g), veh::imports_text(list));
        if (!ok) set_status("Could not write " + imports_path(g).string(), true, 8);
        garage_checked = -10;
        return ok;
    };

    auto open_dialog = [&](int target) {
        {
            std::lock_guard<std::mutex> lock(dialog.mutex);
            if (dialog.open) return;
            dialog.open = true;
            dialog.target = target;
        }
        static const SDL_DialogFileFilter filters[] = {
            {"PlayStation disc images", "cue;bin;iso"},
            {"All files", "*"},
        };
        SDL_ShowOpenFileDialog(
            [](void* user, const char* const* list, int) {
                auto* d = static_cast<DialogResult*>(user);
                std::lock_guard<std::mutex> lock(d->mutex);
                d->path = list && list[0] ? list[0] : "";
                d->ready = true;
            },
            &dialog, window, filters, 2, nullptr, false);
    };

    auto start_game = [&](int g) {
        GameSlot& slot = model.games()[size_t(g)];
        if (!slot.disc_found) {
            open_dialog(g);
            return;
        }
        const std::string disc = slot.disc, title = slot.title;
        playing = g;
        st.busy_title = title;
        st.busy_since = st.time;
        const bool rebuild = model.rebuild_next();
        const std::vector<std::string> args = model.game_args();
        st.busy = true;
        set_status("Getting " + title + " ready", false, 0);
        worker.set_status("");
        worker.start(
            [&host, &worker, disc, rebuild, args](std::string& err) {
                return host.prepare(disc, rebuild, args, [&worker](const std::string& line) { worker.set_status(line); },
                                    err);
            },
            [&, title, rebuild](bool ok, const std::string& err) {
                st.busy = false;
                st.busy_title.clear();
                st.busy_since = -1;
                if (!ok) {
                    set_status(err.empty() ? title + " could not be built" : err, true, 12);
                    return;
                }
                if (rebuild) {
                    model.set_option("rebuild", 0);
                    save();
                }
                set_status("Starting " + title, false, 2);
                // Fade into the game, then hand over.
                st.launch_title = title;
                st.launch_at = launch_at = st.time;
            });
    };

    // target: the game the dialog was opened for, -1 for none, or -2 - game
    // to set that game's disc without starting it.
    auto take_disc = [&](const std::string& path, int target) {
        const bool play_after = target >= 0;
        if (target <= -2) target = -2 - target;
        std::string err;
        const std::string boot = host.identify(path, err);
        const int g = boot.empty() ? -1 : model.game_for_boot(fs::path(boot).filename().string());
        if (g < 0) {
            set_status(err.empty() ? "That disc isn't one of the Twisted Metal games NativeTM knows" : err, true, 10);
            return;
        }
        GameSlot& slot = model.games()[size_t(g)];
        slot.disc = path;
        slot.disc_found = true;
        save();
        if (target >= 0 && target != g)
            set_status("That disc turned out to be " + std::string(slot.title) + ", so it went there instead", false, 6);
        else
            set_status(std::string(slot.title) + " is in and ready to play", false, 4);
        if (play_after) start_game(g);
    };

    auto handle = [&](Request r) {
        if (r.action == Action::none) return;
        if (launch_at >= 0 && r.action != Action::quit) return;  // the game is starting
        if (r.action == Action::online_leave) {
            if (host.cancel_online) host.cancel_online();
            set_status("Leaving the lobby", false, 3);
            return;
        }
        if (worker.busy() && r.action != Action::quit && r.action != Action::open_folder) {
            set_status("One moment: " + st.status, false, 3);
            st.busy = true;
            return;
        }
        switch (r.action) {
        case Action::play: start_game(r.arg); break;
        case Action::surprise:
            start_game(r.arg);
            if (st.busy)
                set_status("Picked " + std::string(model.games()[size_t(r.arg)].title) + " for you. Getting it ready",
                           false, 0);
            break;
        case Action::add_disc: open_dialog(-1); break;
        case Action::change_disc: open_dialog(-2 - r.arg); break;
        case Action::show_disc: {
            const fs::path dir = fs::path(model.games()[size_t(r.arg)].disc).parent_path();
            std::error_code ec;
            if (dir.empty() || !fs::is_directory(dir, ec) || !SDL_OpenURL(file_url(dir).c_str()))
                set_status("Could not open the folder that disc is in", true, 8);
            break;
        }
        case Action::open_folder: {
            const fs::path dir = Folder(r.arg) == Folder::memcards ? host.data_dir / "memcards" : host.data_dir;
            std::error_code ec;
            fs::create_directories(dir, ec);
            if (!SDL_OpenURL(file_url(dir).c_str())) set_status("Could not open " + dir.string(), true, 8);
            break;
        }
        case Action::vehicle_bio:
            if (garage && !garage->bios.empty()) bio_page = (bio_page + 1) % (int(garage->bios.size()) + 1);
            break;
        case Action::change_number:
        case Action::reset_number: {
            const int row = model.tune_row();
            if (!garage || row < 0 || row >= int(garage->stats.size()) || model.garage_vehicle() != garage->vehicle) break;
            veh::GarageStat& s = garage->stats[size_t(row)];
            // A hundredth of the original, rounded to a tidy step.
            long long step = 1;
            for (long long tidy = 1; tidy * 100 <= std::llabs(s.original); tidy *= 10)
                for (int m : {1, 2, 5})
                    if (tidy * m * 100 <= std::llabs(s.original)) step = tidy * m;
            const long long value =
                r.action == Action::reset_number ? s.original : std::clamp(s.value + r.arg * step, s.low, s.high);
            if (value == s.value) break;
            if (garage->vehicle < int(garage->imports.size())) {  // kept with the list of them
                auto& own = garage->imports[size_t(garage->vehicle)].numbers;
                own.erase(std::remove_if(own.begin(), own.end(), [&](const auto& n) { return n.first == s.name; }), own.end());
                if (value != s.original) own.push_back({s.name, value});
                if (!save_imports(garage->game, garage->imports)) break;
                ++number_edits;
                garage->stamp.clear();
                s.value = value;
                break;
            }
            const fs::path file = stats_path(garage->game);
            std::error_code ec;
            fs::create_directories(file.parent_path(), ec);
            std::ifstream in(file, std::ios::binary);
            std::string text{std::istreambuf_iterator<char>(in), {}};
            in.close();
            if (text.empty()) text = veh::stats_template(numbers[garage->game]);
            text = veh::with_number(text, s.name, value, s.original);
            if (!write_file(file, text)) {
                set_status("Could not write " + file.string(), true, 8);
                break;
            }
            ++number_edits;
            garage_checked = st.time;
            garage->stamp.clear();
            garage->stats = veh::garage_stats(garage->which.id, numbers[garage->game], text);
            break;
        }
        case Action::vehicle_sound: {
            if (!garage || garage->sounds.empty() || model.garage_vehicle() != garage->vehicle) {
                set_status("Its sounds are still being read", false, 3);
                break;
            }
            const int n = int(garage->sounds.size());
            const veh::Sound& s = garage->sounds[size_t(sound_at % n)];
            if (speaker) SDL_DestroyAudioStream(speaker);
            speaker = nullptr;
            if (!SDL_WasInit(SDL_INIT_AUDIO)) SDL_InitSubSystem(SDL_INIT_AUDIO);
            const SDL_AudioSpec spec{SDL_AUDIO_S16, 1, s.rate};
            speaker = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
            if (!speaker) {
                set_status(std::string("No sound: ") + SDL_GetError(), true, 6);
                break;
            }
            // One that goes round and round is held for two seconds.
            const int times = s.loops ? std::max(1, int(std::ceil(2.0 / std::max(0.05, s.seconds())))) : 1;
            for (int i = 0; i < times; ++i) SDL_PutAudioStreamData(speaker, s.samples.data(), int(s.samples.size() * 2));
            SDL_FlushAudioStream(speaker);
            SDL_ResumeAudioStreamDevice(speaker);
            set_status("Sound " + std::to_string(sound_at % n + 1) + " of " + std::to_string(n) + (n > 1 ? ". Press again for the next" : ""), false, 4);
            ++sound_at;
            break;
        }
        case Action::save_vehicle: {
            if (!garage || !garage->error.empty() || garage->vehicle < 0 || model.garage_vehicle() != garage->vehicle) {
                set_status("This vehicle is still being read", false, 3);
                break;
            }
            const fs::path dir = host.data_dir / "vehicles" / garage->from / garage->which.id;
            std::error_code ec;
            fs::create_directories(dir, ec);
            bool ok = !ec;
            for (const auto& [name, data] : veh::share_files(garage->model, garage->sounds, garage->bios))
                ok = write_file(dir / name, std::string(data.begin(), data.end())) && ok;
            set_status(ok ? "Saved in " + dir.string() : "Could not write to " + dir.string(), !ok, 8);
            if (ok) SDL_OpenURL(file_url(dir).c_str());
            break;
        }
        case Action::import_vehicle: {
            const int to = import_game();
            if (to < 0 || !garage || garage->which.id.empty() || model.garage_vehicle() != garage->vehicle) {
                set_status("This vehicle is still being read", false, 3);
                break;
            }
            std::vector<veh::Import> list = read_imports(to);
            const std::string there = model.games()[size_t(to)].title;
            const bool added = veh::add_import(list, garage->from, garage->which.id);
            if (!added) {
                set_status(garage->which.name + " is in " + there + " already", false, 5);
                break;
            }
            const char* const who[] = {"nobody drives", "player 1 drives", "player 2 drives", "the computer drives"};
            if (!save_imports(to, list)) break;
            set_status("Added to " + there + ": " + who[int(list.back().driver)] + " it, whichever car they pick", false, 7);
            break;
        }
        case Action::drive_import:
        case Action::import_special:
        case Action::remove_import: {
            if (!garage || garage->vehicle < 0 || garage->vehicle >= int(garage->imports.size()) || model.garage_vehicle() != garage->vehicle) break;
            std::vector<veh::Import> list = garage->imports;
            if (r.action == Action::remove_import) list.erase(list.begin() + garage->vehicle);
            else if (r.action == Action::import_special)
                list[size_t(garage->vehicle)].special = r.arg >= 0 && r.arg < int(veh::import_specials().size()) ? veh::import_specials()[size_t(r.arg)].id : "";
            else veh::set_driver(list, size_t(garage->vehicle), veh::Driver(r.arg & 3));
            save_imports(garage->game, list);
            break;
        }
        case Action::open_mods: {
            fs::path dir = stats_path(r.arg / 2).parent_path();
            if (r.arg % 2) dir /= "files";
            std::error_code ec;
            fs::create_directories(dir, ec);
            if (!SDL_OpenURL(file_url(dir).c_str())) set_status("Could not open " + dir.string(), true, 8);
            break;
        }
        case Action::edit_stats: {
            const fs::path file = stats_path(r.arg);
            std::error_code ec;
            if (!fs::exists(file, ec)) {
                if (!numbers.count(r.arg) || numbers[r.arg].empty()) {
                    set_status("This game's numbers are still being read", false, 3);
                    break;
                }
                fs::create_directories(file.parent_path(), ec);
                write_file(file, veh::stats_template(numbers[r.arg]));
            }
            if (!SDL_OpenURL(file_url(file).c_str())) set_status("Could not open " + file.string(), true, 8);
            else set_status("Save the file and the numbers here change with it", false, 6);
            break;
        }
        case Action::self_test:
            st.busy = true;
            st.busy_title = "Compiler check";
            st.busy_since = st.time;
            set_status("Checking the compiler", false, 0);
            worker.start([&host](std::string& err) { return host.self_test(err); },
                         [&](bool ok, const std::string& err) {
                             st.busy = false;
                             st.busy_title.clear();
                             st.busy_since = -1;
                             if (ok)
                                 set_status("The compiler works, so games will build fine", false, 6);
                             else
                                 set_status("The compiler check failed: " + err, true, 12);
                         });
            break;
        case Action::update: {
            if (!update_found || !host.install_update) break;
            const nativetm::launcher::update::Release rel = *update_found;
            st.busy = true;
            st.busy_title = "Updating to " + rel.tag;
            st.busy_since = st.time;
            set_status("Getting NativeTM " + rel.tag, false, 0);
            worker.set_status("");
            worker.start(
                [&host, &worker, rel](std::string& err) {
                    return host.install_update(rel, [&worker](const std::string& line) { worker.set_status(line); },
                                               err);
                },
                [&, rel](bool ok, const std::string& err) {
                    st.busy = false;
                    st.busy_title.clear();
                    st.busy_since = -1;
                    if (!ok) {
                        set_status(err.empty() ? "The update could not be installed" : err, true, 12);
                        return;
                    }
                    model.clear_update();
                    set_status("Updated to " + rel.tag + ". Restarting", false, 5);
                    restart_after = true;
                    running = false;
                });
            break;
        }
        case Action::online_sign_in:
        case Action::online_profile:
        case Action::online_leaderboard:
        case Action::online_sign_out: {
            if (!host.run_online) break;
            std::vector<std::string> args;
            std::string title, doing;
            InfoKind page = InfoKind::profile;
            const Action a = r.action;
            if (a == Action::online_sign_in) {
                args = {"--sign-in", r.arg == 1 ? "github" : "discord"};
                doing = "Finish signing in in your browser";
            } else if (a == Action::online_profile) {
                args = {"--profile"};
                title = "Profile";
                doing = "Getting your profile";
            } else if (a == Action::online_leaderboard) {
                page = InfoKind::leaderboard;
                const bool level = r.arg < 0;
                args = {"--leaderboard", level ? std::string("level")
                                               : "ranked:" + std::string(model.games()[size_t(r.arg)].id)};
                title = std::string("Leaderboard: ") + (level ? "Level" : model.games()[size_t(r.arg)].title);
                doing = "Getting the leaderboard";
            } else {
                args = {"--sign-out"};
                doing = "Signing out";
            }
            {
                std::lock_guard<std::mutex> lock(feed->mutex);
                feed->lines.clear();
                feed->error.clear();
            }
            st.busy = true;
            st.busy_title = "Online";
            st.busy_since = st.time;
            set_status(doing, false, 0);
            worker.set_status("");
            worker.start(
                [&host, feed, args](std::string& err) {
                    const int code = host.run_online(
                        args,
                        [feed](const std::string& l) {
                            std::lock_guard<std::mutex> lock(feed->mutex);
                            feed->lines.push_back(l);
                            if (const std::string e = online_error(l); !e.empty()) feed->error = e;
                        },
                        err);
                    if (code != 0 && err.empty()) {
                        std::lock_guard<std::mutex> lock(feed->mutex);
                        err = feed->error.empty() ? "The NativeTM server didn't answer" : feed->error;
                    }
                    return code == 0;
                },
                [&, a, page, title](bool ok, const std::string& err) {
                    st.busy = false;
                    st.busy_title.clear();
                    st.busy_since = -1;
                    std::vector<std::string> lines;
                    {
                        std::lock_guard<std::mutex> lock(feed->mutex);
                        lines = feed->lines;
                    }
                    if (!ok) {
                        set_status(err, true, 10);
                        refresh_online();
                        return;
                    }
                    if (a == Action::online_sign_in) {
                        set_status("Signed in", false, 5);
                    } else if (a == Action::online_sign_out) {
                        online_summary.clear();
                        set_status("Signed out", false, 5);
                    } else {
                        std::vector<InfoLine> shown = online_lines(lines);
                        if (shown.empty()) shown.push_back({"", "Nothing here yet"});
                        if (a == Action::online_profile && !shown.empty()) online_summary = shown[0].value;
                        model.set_online_page(page, title, std::move(shown));
                        model.open_info(page);
                        set_status("", false, 0.1);
                    }
                    refresh_online();
                });
            break;
        }
        case Action::online_ranked: {
            if (!host.run_ranked) break;
            const GameSlot& slot = model.games()[size_t(r.arg)];
            const std::string disc = slot.disc, title = std::string("Ranked: ") + slot.title;
            const std::vector<std::string> args = model.game_args();
            {
                std::lock_guard<std::mutex> lock(feed->mutex);
                feed->lobby = {"Joining the ranked queue"};
                feed->error.clear();
                feed->lobby_changed = true;
            }
            lobby_title = title;
            model.set_online_page(InfoKind::lobby, title, {{"", "Getting the game ready"}});
            model.open_info(InfoKind::lobby);
            st.busy = true;
            st.busy_title = title;
            st.busy_since = st.time;
            set_status("Getting " + std::string(slot.title) + " ready", false, 0);
            worker.set_status("");
            worker.start(
                [&host, &worker, feed, disc, args](std::string& err) {
                    const int code = host.run_ranked(
                        disc, args, [&worker](const std::string& l) { worker.set_status(l); },
                        [feed](const std::string& l) {
                            std::lock_guard<std::mutex> lock(feed->mutex);
                            if (const std::string t = ranked_text(l); !t.empty()) {
                                // A new lobby or standings list starts afresh.
                                if (t.rfind("lobby of ", 0) == 0) feed->lobby.clear();
                                feed->lobby.push_back(t);
                                if (feed->lobby.size() > 14) feed->lobby.erase(feed->lobby.begin());
                                feed->lobby_changed = true;
                            } else if (const std::string e = online_error(l); !e.empty()) {
                                feed->error = e;
                            }
                        },
                        err);
                    if (code != 0 && err.empty()) {
                        std::lock_guard<std::mutex> lock(feed->mutex);
                        err = feed->error;
                    }
                    return code == 0;
                },
                [&, title](bool ok, const std::string& err) {
                    st.busy = false;
                    st.busy_title.clear();
                    st.busy_since = -1;
                    if (model.panel() == Model::Panel::info && model.panel_info() == InfoKind::lobby)
                        model.close_panel();
                    if (ok || err.empty())
                        set_status("Left the lobby", false, 5);
                    else
                        set_status(err, true, 10);
                });
            break;
        }
        case Action::quit: running = false; break;
        default: break;
        }
    };

    // The update check runs on its own thread so a slow network never holds
    // up the menu; the loop below picks up what it found.
    struct UpdateCheck {
        std::mutex mutex;
        bool done = false, found = false;
        nativetm::launcher::update::Release release;
        std::string err;
    };
    auto check = std::make_shared<UpdateCheck>();
    if (host.check_update && !model.updates_off()) {
        std::thread([check, fn = host.check_update] {
            nativetm::launcher::update::Release r;
            std::string err;
            const bool found = fn(r, err);
            std::lock_guard<std::mutex> lock(check->mutex);
            check->done = true;
            check->found = found;
            check->release = r;
            check->err = err;
        }).detach();
    } else {
        check->done = true;
    }
    bool check_seen = false;

    // Gamepad sticks: a push past the threshold moves once, then repeats.
    int stick_dir = -1;
    double stick_next = 0;
    auto stick_input = [&](SDL_Gamepad* pad) -> int {
        const float x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.f;
        const float y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.f;
        if (std::max(std::fabs(x), std::fabs(y)) < 0.55f) return -1;
        if (std::fabs(x) > std::fabs(y)) return x < 0 ? int(Input::left) : int(Input::right);
        return y < 0 ? int(Input::up) : int(Input::down);
    };

    // The tests open the menu without a screen and close it after a few frames.
    long frame_limit = -1, frames = 0;
    if (const char* f = SDL_getenv("NATIVETM_MENU_FRAMES")) frame_limit = std::strtol(f, nullptr, 10);

    // Read input as late as each refresh allows (see menu_pacer.h).
    // NATIVETM_MENU_PACING=0 turns this off; NATIVETM_MENU_LATENCY=1 prints,
    // every two seconds, how long frames take to draw and how long input
    // waits until the frame that shows it is handed to the screen.
    MenuPacer pacer;
    if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)))
        pacer.set_refresh(mode->refresh_rate);
    const char* pacing_env = SDL_getenv("NATIVETM_MENU_PACING");
    const bool pacing = !(pacing_env && pacing_env[0] == '0');
    const bool log_latency = SDL_getenv("NATIVETM_MENU_LATENCY") != nullptr;
    Uint64 log_since = SDL_GetTicksNS();
    double log_draw = 0, log_lag = 0, log_worst = 0;
    long log_frames = 0, log_inputs = 0;

    while (running) {
        if (pacing) {
            const Uint64 wait = pacer.wait_ns(SDL_GetTicksNS());
            if (wait > 0) SDL_DelayPrecise(wait);
        }
        const Uint64 frame_began = SDL_GetTicksNS();
        Uint64 first_input = 0;  // when the oldest input read this frame arrived
        if (frame_limit >= 0 && frames >= frame_limit) {
            std::printf("[nativetm] the menu drew %ld frames\n", frames);
            save();
            break;
        }
        ++frames;
        const Uint64 now = SDL_GetTicksNS();
        const double dt = std::min(0.1, double(now - last) / 1e9);
        last = now;
        st.time = double(now - start) / 1e9;

        // Some systems never say a drag left the window; let the edges go
        // dark again once it has stopped moving over it for a while.
        if (st.drop_hover && st.time - drop_seen > 1.5) st.drop_hover = false;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_WHEEL:
                if (first_input == 0 || e.common.timestamp < first_input) first_input = e.common.timestamp;
                break;
            default: break;
            }
            switch (e.type) {
            case SDL_EVENT_QUIT: running = false; break;
            case SDL_EVENT_WINDOW_MOVED:
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
            case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
                note_place();
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                // A disc may have been moved, renamed or put back while the
                // launcher was in the background; and saves made elsewhere.
                if (launch_at < 0 && !worker.busy()) {
                    check_discs();
                    check_cards();
                }
                break;
            case SDL_EVENT_DROP_BEGIN:
            case SDL_EVENT_DROP_POSITION:
                st.drop_hover = true;
                drop_seen = st.time;
                break;
            case SDL_EVENT_DROP_COMPLETE:
                st.drop_hover = false;
                break;
            case SDL_EVENT_DROP_FILE: {
                st.drop_hover = false;
                if (!e.drop.data) break;
                const std::string path = e.drop.data;
                std::error_code ec;
                if (launch_at >= 0) break;
                if (worker.busy())
                    set_status("One moment: a game is still being got ready", false, 4);
                else if (fs::is_directory(path, ec))
                    set_status("That's a folder. Drop the disc image itself", true, 6);
                else
                    take_disc(path, -1);
                break;
            }
            case SDL_EVENT_KEY_DOWN: {
                st.pad_hints = false;
                const SDL_Keycode k = e.key.key;
                if (k == SDLK_F11 || (k == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
                    const bool fs_now = SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN;
                    SDL_SetWindowFullscreen(window, !fs_now);
                    break;
                }
                if (k == SDLK_LEFT) handle(key(Input::left));
                else if (k == SDLK_RIGHT) handle(key(Input::right));
                else if (k == SDLK_UP) handle(key(Input::up));
                else if (k == SDLK_DOWN) handle(key(Input::down));
                else if (k == SDLK_Q) handle(key(Input::prev_tab));
                else if (k == SDLK_W) handle(key(Input::next_tab));
                else if (k == SDLK_HOME) handle(key(Input::first));
                else if (k == SDLK_END) handle(key(Input::last));
                else if (k == SDLK_PAGEUP) handle(key(Input::page_up));
                else if (k == SDLK_PAGEDOWN) handle(key(Input::page_down));
                else if (k == SDLK_TAB || k == SDLK_MENU || k == SDLK_APPLICATION) {
                    if (!e.key.repeat) handle(key(Input::options));
                }
                else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
                    if (!e.key.repeat) handle(key(Input::confirm));
                } else if (k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
                    if (!e.key.repeat) handle(key(Input::back));
                }
                break;
            }
            case SDL_EVENT_GAMEPAD_ADDED:
                if (SDL_Gamepad* p = SDL_OpenGamepad(e.gdevice.which)) pads.push_back(p);
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                for (size_t i = 0; i < pads.size(); ++i)
                    if (SDL_GetGamepadID(pads[i]) == e.gdevice.which) {
                        SDL_CloseGamepad(pads[i]);
                        pads.erase(pads.begin() + long(i));
                        break;
                    }
                break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                st.pad_hints = true;
                switch (e.gbutton.button) {
                case SDL_GAMEPAD_BUTTON_DPAD_LEFT: handle(key(Input::left)); break;
                case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: handle(key(Input::right)); break;
                case SDL_GAMEPAD_BUTTON_DPAD_UP: handle(key(Input::up)); break;
                case SDL_GAMEPAD_BUTTON_DPAD_DOWN: handle(key(Input::down)); break;
                case SDL_GAMEPAD_BUTTON_SOUTH:
                case SDL_GAMEPAD_BUTTON_START: handle(key(Input::confirm)); break;
                case SDL_GAMEPAD_BUTTON_EAST:
                case SDL_GAMEPAD_BUTTON_BACK: handle(key(Input::back)); break;
                case SDL_GAMEPAD_BUTTON_NORTH: handle(key(Input::options)); break;
                case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: handle(key(Input::prev_tab)); break;
                case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: handle(key(Input::next_tab)); break;
                default: break;
                }
                break;
            case SDL_EVENT_MOUSE_MOTION:
                // Moving the mouse only switches the hints back to keys; it
                // never moves the selection (see pointer.h).
                if (std::fabs(e.motion.xrel) + std::fabs(e.motion.yrel) >= 2.f) st.pad_hints = false;
                // On the Vehicles page it shows the vehicle it is over.
                if (model.category() == Model::kMods) {
                    SDL_ConvertEventToRenderCoordinates(renderer, &e);
                    int ow = 1, oh = 1;
                    SDL_GetCurrentRenderOutputSize(renderer, &ow, &oh);
                    const Hit* over = hit_at(scene.hits(), e.motion.x * float(tex_w) / float(std::max(1, ow)),
                                             e.motion.y * float(tex_h) / float(std::max(1, oh)));
                    model.hover_vehicle(over && over->category == Model::kMods ? over->item : -1);
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                st.pad_hints = false;
                if (e.wheel.y > 0) handle(pointer(model, Pointer::wheel_up, nullptr));
                if (e.wheel.y < 0) handle(pointer(model, Pointer::wheel_down, nullptr));
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                if (e.button.button != SDL_BUTTON_LEFT && e.button.button != SDL_BUTTON_RIGHT) break;
                SDL_ConvertEventToRenderCoordinates(renderer, &e);
                int ow = 1, oh = 1;
                SDL_GetCurrentRenderOutputSize(renderer, &ow, &oh);
                const float sx = float(tex_w) / float(std::max(1, ow)), sy = float(tex_h) / float(std::max(1, oh));
                st.pad_hints = false;
                const Hit* hit = hit_at(scene.hits(), e.button.x * sx, e.button.y * sy);
                handle(pointer(model, e.button.button == SDL_BUTTON_RIGHT ? Pointer::right : Pointer::left, hit));
                break;
            }
            default: break;
            }
        }

        // Which PlayStation buttons are held, from the keys the games use and
        // from every pad, so the Keyboard and Gamepad pages can light them.
        {
            unsigned held = 0;
            if (SDL_GetKeyboardFocus() == window) {
                const bool* keys = SDL_GetKeyboardState(nullptr);
                struct KeyBit { SDL_Scancode key; unsigned bit; };
                static const KeyBit key_bits[] = {
                    {SDL_SCANCODE_UP, button::up},       {SDL_SCANCODE_DOWN, button::down},
                    {SDL_SCANCODE_LEFT, button::left},   {SDL_SCANCODE_RIGHT, button::right},
                    {SDL_SCANCODE_Z, button::cross},     {SDL_SCANCODE_X, button::circle},
                    {SDL_SCANCODE_A, button::square},    {SDL_SCANCODE_S, button::triangle},
                    {SDL_SCANCODE_Q, button::l1},        {SDL_SCANCODE_W, button::r1},
                    {SDL_SCANCODE_1, button::l2},        {SDL_SCANCODE_2, button::r2},
                    {SDL_SCANCODE_RETURN, button::start}, {SDL_SCANCODE_RSHIFT, button::select},
                };
                for (const KeyBit& kb : key_bits)
                    if (keys[kb.key]) held |= kb.bit;
            }
            struct PadBit { SDL_GamepadButton b; unsigned bit; };
            static const PadBit pad_bits[] = {
                {SDL_GAMEPAD_BUTTON_DPAD_UP, button::up},       {SDL_GAMEPAD_BUTTON_DPAD_DOWN, button::down},
                {SDL_GAMEPAD_BUTTON_DPAD_LEFT, button::left},   {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, button::right},
                {SDL_GAMEPAD_BUTTON_SOUTH, button::cross},      {SDL_GAMEPAD_BUTTON_EAST, button::circle},
                {SDL_GAMEPAD_BUTTON_WEST, button::square},      {SDL_GAMEPAD_BUTTON_NORTH, button::triangle},
                {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, button::l1}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, button::r1},
                {SDL_GAMEPAD_BUTTON_START, button::start},      {SDL_GAMEPAD_BUTTON_BACK, button::select},
                {SDL_GAMEPAD_BUTTON_LEFT_STICK, button::l3},    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, button::r3},
            };
            for (SDL_Gamepad* p : pads) {
                for (const PadBit& pb : pad_bits)
                    if (SDL_GetGamepadButton(p, pb.b)) held |= pb.bit;
                if (SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000) held |= button::l2;
                if (SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000) held |= button::r2;
            }
            st.held = held;
        }

        // Left sticks.
        int dir = -1;
        for (SDL_Gamepad* p : pads)
            if ((dir = stick_input(p)) >= 0) break;
        if (dir < 0) {
            stick_dir = -1;
        } else if (dir != stick_dir || st.time >= stick_next) {
            stick_next = st.time + (dir != stick_dir ? 0.38 : 0.12);
            stick_dir = dir;
            st.pad_hints = true;
            handle(key(Input(dir)));
        }
        st.controllers = int(pads.size());

        // A disc chosen in the file dialog.
        {
            std::string path;
            int target = -1;
            bool ready = false;
            {
                std::lock_guard<std::mutex> lock(dialog.mutex);
                if (dialog.ready) {
                    ready = true;
                    path = dialog.path;
                    target = dialog.target;
                    dialog.ready = dialog.open = false;
                }
            }
            if (ready && !path.empty()) take_disc(path, target);
        }

        if (!check_seen) {
            std::lock_guard<std::mutex> lock(check->mutex);
            if (check->done) {
                check_seen = true;
                if (check->found) {
                    update_found = check->release;
                    model.set_update(check->release.tag, check->release.size);
                    if (model.updates_automatic() && !worker.busy() && launch_at < 0) {
                        handle({Action::update, 0});
                    } else {
                        set_status("NativeTM " + check->release.tag + " is out. Update it from System", false, 8);
                    }
                } else if (!check->err.empty()) {
                    std::fprintf(stderr, "[nativetm] update check: %s\n", check->err.c_str());
                }
            }
        }

        worker.poll();
        {
            std::lock_guard<std::mutex> lock(feed->mutex);
            if (feed->lobby_changed) {
                feed->lobby_changed = false;
                std::vector<InfoLine> lines;
                for (const std::string& l : feed->lobby) lines.push_back({"", l});
                model.set_online_page(InfoKind::lobby, lobby_title, std::move(lines));
            }
        }
        if (worker.busy()) {
            const std::string line = worker.status();
            if (!line.empty()) st.status = line;
        }
        if (!st.busy && st.time > status_until) st.status.clear();

        if (launch_at >= 0 && (model.reduce_motion() || st.time - launch_at >= 0.6)) {
            launch_at = -1;
            play_ready = true;
        }
        if (play_ready) {
            play_ready = false;
            SDL_HideWindow(window);
            std::string err;
            const auto began = std::chrono::steady_clock::now();
            const int code = host.play(err);
            const long long secs =
                std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - began).count();
            model.set_now(static_cast<long long>(std::time(nullptr)));
            if (playing >= 0) model.record_play(playing, secs);
            st.launch_at = -1;
            st.launch_title.clear();
            SDL_ShowWindow(window);
            SDL_RaiseWindow(window);
            check_discs();
            check_cards();
            if (model.dirty()) save();
            if (code < 0)
                set_status(err, true, 12);
            else if (code != 0)
                set_status("The game closed with an error (code " + std::to_string(code) + ")", true, 10);
            else
                st.status.clear();
            last = SDL_GetTicksNS();
            pacer.reset();
            continue;
        }

        model.set_now(static_cast<long long>(std::time(nullptr)));
        model.update(dt, model.reduce_motion());
        if (model.dirty()) save();
        format_clock(st, twelve_hour);

        // Draw at the window's size, but no larger than 1080 rows: above
        // that the picture is scaled up smoothly instead.
        int ow = 1280, oh = 720;
        SDL_GetCurrentRenderOutputSize(renderer, &ow, &oh);
        int w = std::max(1, ow), h = std::max(1, oh);
        if (h > 1080) {
            w = int(std::lround(double(w) * 1080.0 / h));
            h = 1080;
        }
        if (w != tex_w || h != tex_h || !texture) {
            if (texture) SDL_DestroyTexture(texture);
            texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
            if (!texture) {
                std::fprintf(stderr, "[nativetm] %s\n", SDL_GetError());
                break;
            }
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
            tex_w = w;
            tex_h = h;
            canvas.resize(w, h);
        }
        update_garage(std::clamp(st.time - garage_drawn, 0.0, 0.1));
        garage_drawn = st.time;
        // Each slice of rows goes straight into the texture once drawn.
        void* pixels = nullptr;
        int pitch = 0;
        if (SDL_LockTexture(texture, nullptr, &pixels, &pitch)) {
            scene.draw(canvas, model, st, static_cast<uint32_t*>(pixels), pitch / 4);
            SDL_UnlockTexture(texture);
        } else {
            scene.draw(canvas, model, st);
        }
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, texture, nullptr, nullptr);
        const Uint64 present_began = SDL_GetTicksNS();
        SDL_RenderPresent(renderer);
        const Uint64 presented = SDL_GetTicksNS();
        pacer.drew(present_began - frame_began);
        pacer.presented(presented, presented - present_began);

        if (log_latency) {
            log_draw += double(present_began - frame_began) / 1e6;
            ++log_frames;
            if (first_input != 0 && presented > first_input) {
                const double lag = double(presented - first_input) / 1e6;
                log_lag += lag;
                log_worst = std::max(log_worst, lag);
                ++log_inputs;
            }
            if (presented - log_since >= 2000000000ull) {
                std::printf("[nativetm] menu: draw %.1f ms, input to screen %.1f ms (worst %.1f, %ld inputs), "
                            "pacing %s, refresh %.2f ms\n",
                            log_draw / double(log_frames), log_inputs ? log_lag / double(log_inputs) : 0.0, log_worst,
                            log_inputs, pacing && pacer.active() ? "on" : "off", pacer.period_ms());
                std::fflush(stdout);
                log_since = presented;
                log_draw = log_lag = log_worst = 0;
                log_frames = log_inputs = 0;
            }
        }
    }

    note_place();
    model.set_window_place(place);
    if (worker.busy()) {
        // Let a build that is under way finish rather than cut it off.
        SDL_HideWindow(window);
        worker.join();
    }
    if (model.dirty()) save();
    for (SDL_Gamepad* p : pads) SDL_CloseGamepad(p);
    if (texture) SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    if (restart_after && host.restart) {
        std::string err;
        if (!host.restart(err)) std::fprintf(stderr, "[nativetm] %s\n", err.c_str());
    }
    return exit_code;
}
