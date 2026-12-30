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
#include <set>
#include <sstream>
#include <thread>

#include "canvas.h"
#include "model.h"
#include "menu_pacer.h"
#include "picture.h"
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

// A picture's middle square made side pixels wide, every pixel of it counted.
Face face_from(const std::vector<uint8_t>& rgba, int from, int side) {
    Face f;
    if (from <= 0 || side <= 0 || rgba.size() < size_t(from) * size_t(from) * 4) return f;
    f.side = side = std::min(side, from);
    f.pixels.resize(size_t(side) * size_t(side));
    const double k = double(from) / side;
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            double sum[4] = {}, all = 0;
            for (int sy = int(y * k); sy < std::min(from, int(std::ceil((y + 1) * k))); ++sy)
                for (int sx = int(x * k); sx < std::min(from, int(std::ceil((x + 1) * k))); ++sx) {
                    const double w = (std::min((x + 1) * k, sx + 1.0) - std::max(x * k, double(sx))) * (std::min((y + 1) * k, sy + 1.0) - std::max(y * k, double(sy)));
                    const uint8_t* p = &rgba[(size_t(sy) * size_t(from) + size_t(sx)) * 4];
                    for (int c = 0; c < 3; ++c) sum[c] += w * p[c] * p[3];
                    sum[3] += w * p[3];
                    all += w;
                }
            const auto part = [&](double v) { return uint32_t(std::clamp(v, 0.0, 255.0) + 0.5); };
            const double a = std::max(sum[3], 1e-9);
            f.pixels[size_t(y) * size_t(side) + size_t(x)] =
                part(sum[0] / a) | part(sum[1] / a) << 8 | part(sum[2] / a) << 16 | part(sum[3] / std::max(all, 1e-9)) << 24;
        }
    return f;
}

bool is_picture_file(const std::string& path) {
    std::string e = fs::path(path).extension().string();
    for (char& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
    return e == ".png" || e == ".jpg" || e == ".jpeg" || e == ".gif";
}
constexpr int kForPicture = -2;  // the file dialog was opened for a profile picture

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
    double capture_since = -1; // when the launcher began waiting for a new key or button
    int exit_code = 0;
    bool restart_after = false;
    std::optional<nativetm::launcher::update::Release> update_found;
    const Uint64 start = SDL_GetTicksNS();
    Uint64 last = start;

    // What the online commands print, gathered on their own threads.
    struct OnlineFeed {
        std::mutex mutex;
        std::vector<std::string> lines;
        std::string error;
        nativetm::launcher::Asked asked = nativetm::launcher::Asked::nothing;  // what the sign-in is waiting for
        std::string recovery;  // the code that came with the account
        Lobby lobby;
        bool lobby_changed = false;
    };
    auto feed = std::make_shared<OnlineFeed>();
    std::vector<bool> ranked_open;
    for (const GameSlot& g : model.games()) ranked_open.push_back(host.ranked_open && host.ranked_open(g.id));
    // How the server signs people in, asked for while nobody is.
    struct {
        bool name = true, discord = true, github = true, silent = false;
        double next = 0;
    } ways;
    auto refresh_online = [&] {
        OnlineState o;
        o.available = host.online_available;
        o.signed_in = o.available && host.online_signed_in && host.online_signed_in();
        o.ranked_open = ranked_open;
        o.by_name = ways.name;
        o.by_discord = ways.discord;
        o.by_github = ways.github;
        o.silent = ways.silent;
        o.unlocks = host.unlocks;
        model.set_online(o);
        if (!o.signed_in) {
            model.set_profile(nullptr);
            st.profile_note.clear();
        }
    };
    refresh_online();
    bool preparing = false;  // the worker is getting a game ready
    bool online_busy = false, naming = false;  // the worker runs an online command; it waits for a name
    std::string offered_name;
    // The profile and the leaderboards are fetched in the background when
    // their page shows, one at a time.
    Worker quiet;
    bool want_profile = true, want_board[2] = {true, true};
    auto fetch = [&](std::vector<std::string> args, std::function<void(bool, const std::vector<std::string>&, const std::string&)> done) {
        struct Got {
            std::vector<std::string> lines;
            std::string error;
        };
        auto got = std::make_shared<Got>();
        quiet.start(
            [&host, got, args](std::string& err) {
                const int code = host.run_online(
                    args,
                    [got](const std::string& l) {
                        got->lines.push_back(l);
                        if (const std::string e = online_error(l); !e.empty()) got->error = e;
                    },
                    true, err);
                if (code != 0 && err.empty()) err = got->error.empty() ? "The NativeTM server didn't answer" : got->error;
                return code == 0;
            },
            [got, done](bool ok, const std::string& err) { done(ok, got->lines, err); });
    };
    auto update_online = [&] {
        quiet.poll();
        if (model.category() != Model::kOnline || !host.online_available || !host.run_online || quiet.busy() || online_busy) return;
        const bool signed_in = model.online().signed_in;
        const int board = model.board_shown();
        if (board >= 0 && want_board[board]) {
            want_board[board] = false;
            fetch({"--leaderboard", board ? "ranked" : "level"}, [&, board](bool ok, const std::vector<std::string>& lines, const std::string& err) {
                Model::BoardPage page = model.board(board);
                Board rows;
                if (ok && read_board(lines, rows)) page = {true, false, "", rows};
                else if (!page.known) page.note = err.empty() ? "The leaderboard couldn't be read" : err;
                model.set_board(board, page);
            });
        } else if (!signed_in && st.time >= ways.next) {
            ways.next = st.time + 1e9;
            fetch({"--sign-in-ways"}, [&](bool ok, const std::vector<std::string>& lines, const std::string&) {
                for (const std::string& l : lines) nativetm::launcher::read_ways(l, ways.name, ways.discord, ways.github);
                ways.silent = !ok;
                ways.next = st.time + (ok ? 600 : 15);
                refresh_online();
            });
        } else if (signed_in && want_profile) {
            want_profile = false;
            fetch({"--profile"}, [&](bool ok, const std::vector<std::string>& lines, const std::string& err) {
                OnlineProfile p;
                if (!model.online().signed_in) return;
                if (ok && read_profile(lines, p)) model.set_profile(&p), st.profile_note.clear();
                else if (!model.profile()) st.profile_note = err.empty() ? "Your profile couldn't be read" : err;
            });
        }
    };

    // The open line to the server: friends, messages, invitations, pictures.
    // Its lines come in on a thread of its own, which starts it again if it ends.
    struct PeopleLine {
        std::mutex mutex;
        std::vector<std::string> lines;
        std::atomic<bool> stop{false}, ended{false};
        std::thread thread;
    };
    auto line_in = std::make_shared<PeopleLine>();
    if (host.online_available && host.run_people)
        line_in->thread = std::thread([line_in, run = host.run_people] {
            while (!line_in->stop) {
                std::string err;
                run([line_in](const std::string& l) {
                    std::lock_guard<std::mutex> lock(line_in->mutex);
                    line_in->lines.push_back(l);
                }, err);
                for (int i = 0; i < 20 && !line_in->stop; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            line_in->ended = true;
        });
    auto tell = [&](const std::vector<std::string>& parts) {
        if (host.tell_people) host.tell_people(nativetm::launcher::people_request(parts));
    };
    std::map<std::string, Face> faces;               // small pictures, by which one it is
    std::map<std::string, std::string> face_files;   // their frames
    std::set<std::string> face_asked;                // never twice, even when it failed
    std::map<std::string, double> seen_at;           // when each page was asked for
    std::string face_waiting, draft;                 // the picture being fetched; the message being sent
    std::string shown_before;
    double shown_since = 0, people_at = -100, face_since = 0;
    Worker face_worker;
    std::string portrait_is;                         // whose frames are held: a picture, or the file being tried
    std::string trying;                              // the player's file, and its frames once it has been read
    std::shared_ptr<nativetm::Picture> portrait_frames;
    std::string trying_frames;
    Face portrait;
    const void* portrait_drawn = nullptr;            // the frame portrait was made from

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
        // It also stops a game that is being built.
        if (in == Input::back && preparing && worker.busy() && host.stop_prepare && model.panel() == Model::Panel::none) {
            host.stop_prepare();
            worker.set_status("Stopping");
            return {};
        }
        // Back stops an online command that is taking its time, such as a
        // sign-in left open in the browser.
        if (in == Input::back && online_busy && model.panel() == Model::Panel::none) return {Action::online_leave, 0};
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
                {
                    std::ifstream in(imports_path(g), std::ios::binary);
                    next->list.any = veh::any_vehicle(std::string{std::istreambuf_iterator<char>(in), {}});
                }
                for (size_t to = 0; to < model.games().size(); ++to)
                    if (int(to) != g && veh::takes_imports(model.games()[to].id)) next->list.imports_to.push_back({int(to), model.games()[to].title});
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
                        for (const veh::Special& s : veh::import_specials(id)) next->list.specials.push_back(s.name);
                        std::map<std::string, std::vector<veh::NamedNumber>> others;  // the games they came from
                        for (int i = 0; i < brought; ++i) {
                            const veh::Import& from = next->imports[size_t(i)];
                            for (const veh::GarageVehicle& c : veh::garage_vehicles(from.game)) {
                                if (c.id != from.vehicle) continue;
                                GarageRow row{c.name, 0, !c.bios.empty(), 0, !c.sounds.empty(), sources[size_t(i)].title, int(from.driver)};
                                if (const veh::Special* s = veh::special_of(from, id)) row.special = s->name, row.special_chosen = !from.special.empty();
                                row.boss = veh::is_boss(from.game, from.vehicle);
                                next->list.rows.push_back(row);
                                if (!others.count(from.game)) others[from.game] = host.stat_numbers(from.game, sources[size_t(i)].disc);
                                const std::vector<veh::GarageStat> stats = veh::imported_stats(from, id, others[from.game], *known);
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
        {
            const GarageRow& row = garage->list.rows[size_t(v)];
            static const char* const drives[] = {"Nobody", "Player 1", "Player 2", "The computer"};
            const int bios = int(garage->bios.size()), sounds = int(garage->sounds.size());
            if (!row.from.empty()) card.facts.push_back({"Driven by", drives[row.driver & 3]});
            if (!row.special.empty()) card.facts.push_back({row.special_chosen ? "Special (yours)" : "Special", row.special});
            card.facts.push_back({"Bio", bios == 0 ? "None on the disc" : bios == 1 ? "1 page" : std::to_string(bios) + " pages"});
            card.facts.push_back({"Sounds", sounds == 0 ? "Shared by all" : std::to_string(sounds) + " of its own"});
            if (card.facts.size() < 4)
                card.facts.push_back({"Your changes", row.changed == 0 ? "None" : row.changed == 1 ? "1 number" : std::to_string(row.changed) + " numbers"});
        }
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
            const int size = Scene::vehicle_size(tex_w, tex_h);
            veh::draw_preview(garage->model, view, size, size, picture);
            card.width = picture.width;
            card.height = picture.height;
            card.pixels = picture.pixels;
            card.ground = {view.turn, view.wheels, picture.ground};
        }
        st.vehicle = &card;
    };

    // Small pictures of every vehicle on the Mods list, and one vehicle at a
    // time turning on the Games page, all from the player's own discs. Both are
    // read on a thread of their own, a little after the page settles.
    struct Shelf {
        std::string stamp;
        int size = 0;
        std::vector<std::vector<uint32_t>> pictures;
    };
    std::map<int, std::shared_ptr<Shelf>> shelves;  // per game
    Worker shelf_worker;
    struct Turning {
        int game = -1;
        std::string disc, name;
        veh::Vehicle model;
        bool ok = false;
    };
    Worker hero_worker;
    std::shared_ptr<Turning> hero_now, hero_next;
    veh::Image hero_picture;
    Hero hero;
    double hero_since = 0, hero_settled = 0;
    int hero_game = -1, hero_at = int(std::time(nullptr) % 97);
    auto update_shelf = [&] {
        shelf_worker.poll();
        st.thumbs = nullptr;
        const int g = model.garage_game();
        if (model.category() != Model::kMods || g < 0 || !garage || garage->game != g || !host.vehicle_file) return;
        const int size = std::clamp(tex_h / 10, 44, 108);
        // What the pictures depend on: the files, but not the numbers.
        std::string stamp = model.games()[size_t(g)].disc + "|" + std::to_string(size);
        for (const veh::Import& i : garage->imports) stamp += "|" + i.game + "." + i.vehicle;
        for (const std::string& f : garage->list.files) stamp += "|" + f;
        const auto have = shelves.find(g);
        if (have != shelves.end()) {
            if (have->second->pictures.size() == garage->list.rows.size()) st.thumbs = &have->second->pictures, st.thumb_size = have->second->size;
            if (have->second->stamp == stamp) return;
        }
        if (shelf_worker.busy() || garage_worker.busy()) return;
        struct One {
            std::string game, disc;
            veh::GarageVehicle which;
        };
        std::vector<One> all;
        for (const veh::Import& i : garage->imports) {
            const int from = game_named(i.game);
            for (const veh::GarageVehicle& c : veh::garage_vehicles(i.game))
                if (c.id == i.vehicle) all.push_back({i.game, from < 0 ? "" : model.games()[size_t(from)].disc, c});
        }
        for (const veh::GarageVehicle& c : veh::garage_vehicles(model.games()[size_t(g)].id))
            all.push_back({model.games()[size_t(g)].id, model.games()[size_t(g)].disc, c});
        auto next = std::make_shared<Shelf>();
        next->stamp = stamp;
        next->size = size;
        shelf_worker.start(
            [&host, next, all, size](std::string&) {
                for (const One& one : all) {
                    veh::Vehicle v;
                    std::string why;
                    veh::Image image;
                    const auto read = [&](const std::string& path, std::vector<uint8_t>& out) {
                        return !one.disc.empty() && host.vehicle_file(one.game, one.disc, path, out);
                    };
                    if (veh::load_garage_car(one.which, read, v, why)) {
                        veh::PreviewView view;
                        view.turn = 2.4f;
                        veh::draw_preview(v, view, size, size, image);
                    }
                    next->pictures.push_back(std::move(image.pixels));
                }
                return true;
            },
            [&, next, g](bool, const std::string&) { shelves[g] = next; });
    };
    auto update_hero = [&](double dt) {
        hero_worker.poll();
        st.hero = nullptr;
        int g = -1;
        if (model.category() == Model::kGames) {
            const std::vector<Item> list = model.items(Model::kGames);
            const int at = model.item(Model::kGames);
            if (at >= 0 && at < int(list.size()) && list[size_t(at)].action == Action::play && model.games()[size_t(list[size_t(at)].arg)].disc_found)
                g = list[size_t(at)].arg;
        }
        if (g != hero_game) hero_game = g, hero_settled = st.time;
        if (g < 0 || !host.vehicle_file || worker.busy()) return;
        const std::string& disc = model.games()[size_t(g)].disc;
        const auto fits = [&](const std::shared_ptr<Turning>& t) { return t && t->ok && t->game == g && t->disc == disc; };
        if (!fits(hero_now)) hero_now = nullptr, hero.shown = 0;
        // Each stays for a while; the next one is read before it leaves.
        const double age = st.time - hero_since;
        const bool leave = hero_now && age > 14 && fits(hero_next);
        const float step = model.reduce_motion() ? 1.f : float(dt / 0.45);
        hero.shown = std::clamp(hero.shown + (hero_now && !leave ? step : -step), 0.f, 1.f);
        if ((!hero_now || (leave && hero.shown <= 0)) && fits(hero_next)) {
            hero_now = hero_next;
            hero_next = nullptr;
            hero_since = st.time;
            hero.shown = 0;
        }
        if (!fits(hero_next) && !hero_worker.busy() && (hero_now ? age > 8 : st.time - hero_settled > 0.25)) {
            const std::vector<veh::GarageVehicle> all = veh::garage_vehicles(model.games()[size_t(g)].id);
            if (!all.empty()) {
                auto next = std::make_shared<Turning>();
                next->game = g;
                next->disc = disc;
                const veh::GarageVehicle which = all[size_t(hero_at = (hero_at + 5) % int(all.size()))];
                next->name = which.name;
                hero_worker.start(
                    [&host, next, which, id = model.games()[size_t(g)].id](std::string& err) {
                        next->ok = veh::load_garage_car(which, [&](const std::string& path, std::vector<uint8_t>& out) {
                            return host.vehicle_file(id, next->disc, path, out);
                        }, next->model, err);
                        return next->ok;
                    },
                    [&, next](bool ok, const std::string&) {
                        if (ok) hero_next = next;
                        else hero_settled = st.time + 5;  // don't try over and over
                    });
            }
        }
        if (!hero_now) return;
        veh::PreviewView view;
        const float t = model.reduce_motion() ? 0.f : float(age);
        view.turn = 2.2f + t * 0.5f;
        view.wheels = t * 4.f;
        const int size = Scene::hero_size(tex_w, tex_h);
        veh::draw_preview(hero_now->model, view, size, size, hero_picture);
        hero.game = g;
        hero.width = hero_picture.width;
        hero.height = hero_picture.height;
        hero.pixels = &hero_picture.pixels;
        hero.name = hero_now->name;
        hero.ground = {view.turn, view.wheels, hero_picture.ground};
        st.hero = &hero;
    };

    auto set_status = [&](std::string text, bool error, double secs) {
        std::replace(text.begin(), text.end(), '\n', ' ');  // one line, whatever it came from
        st.status = text;
        st.error = error;
        status_until = secs > 0 ? st.time + secs : 1e30;
    };
    auto any_rival = [&](int g) {
        std::ifstream in(imports_path(g), std::ios::binary);
        return veh::any_vehicle(std::string{std::istreambuf_iterator<char>(in), {}});
    };
    auto save_imports = [&](int g, const std::vector<veh::Import>& list, int any = -1) {
        std::error_code ec;
        fs::create_directories(imports_path(g).parent_path(), ec);
        const bool ok = write_file(imports_path(g), veh::imports_text(list, any < 0 ? any_rival(g) : any > 0));
        if (!ok) set_status("Could not write " + imports_path(g).string(), true, 8);
        garage_checked = -10;
        return ok;
    };

    auto try_picture = [&](const std::string& path) {
        if (!model.people().ready) {
            set_status(model.online().signed_in ? "The NativeTM server isn't answering" : "Sign in under Online to have a profile picture", true, 6);
            return;
        }
        trying = path;
        trying_frames.clear();
        set_status("Reading the picture", false, 0);
        tell({"picture-try", path});
    };
    auto hear = [&](const nativetm::launcher::PeopleNews& n) {
        using Kind = nativetm::launcher::PeopleNews::Kind;
        const bool talking = model.panel() == Model::Panel::info && model.panel_info() == InfoKind::talk;
        const auto notice = [&](const std::string& t, double secs) {
            if (!st.busy) set_status(t, false, secs);
            if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS)) SDL_FlashWindow(window, SDL_FLASH_UNTIL_FOCUSED);
        };
        switch (n.kind) {
        case Kind::ready:
            seen_at.clear();
            face_waiting.clear();
            st.sending = -1;
            if (!model.people().ready) break;
            people_at = -100;
            tell({"see", model.people().me.name});
            if (talking) tell({"talk", model.about()});
            break;
        case Kind::offline:
            face_waiting.clear();
            st.sending = -1;
            if (talking) st.person_note = "The NativeTM server isn't answering. NativeTM keeps trying";
            break;
        case Kind::message:
            if (talking && model.about() == n.name) tell({"talk", n.name});
            else notice(n.name + ": " + (n.text.size() > 70 ? n.text.substr(0, 67) + "..." : n.text), 7);
            people_at = -100;
            break;
        case Kind::asked: notice(n.name + " wants to be friends. Answer under Online, Friends", 7), people_at = -100; break;
        case Kind::friends: notice("You and " + n.name + " are friends now", 6), people_at = -100, seen_at.erase(n.name); break;
        case Kind::changed: people_at = -100, seen_at.erase(n.name); break;
        case Kind::invite: notice(n.name + " wants to play a match with you. Answer under Online, Friends", 12); break;
        case Kind::picture:
            face_waiting.clear();
            if (!n.text.empty() && !n.file.empty()) face_files[n.text] = n.file;
            break;
        case Kind::tried:
            if (trying.empty()) break;
            trying_frames = n.file;
            set_status("", false, 0.1);
            model.offer_picture();
            break;
        case Kind::sending: st.sending = n.percent; break;
        case Kind::mine:
            st.sending = -1;
            trying.clear();
            trying_frames.clear();
            set_status(model.people().me.picture.empty() ? "Your picture is gone" : "Everyone sees your new picture now", false, 5);
            break;
        case Kind::done:
            if (n.name == "tie") people_at = -100;
            if (n.name == "say") {
                draft.clear();
                tell({"talk", n.text});
            }
            break;
        case Kind::failed: {
            std::string why = n.text;
            if (!why.empty()) why[0] = char(std::toupper(static_cast<unsigned char>(why[0])));
            if (n.name == "say" && !draft.empty()) {
                // What they wrote comes back, to try again.
                if (talking || model.panel() == Model::Panel::none) {
                    model.ask_message(draft);
                    model.set_text_note(why);
                } else {
                    set_status(why, true, 8);
                }
                draft.clear();
            } else if (n.name == "see" || n.name == "talk") {
                st.person_note = why;
            } else if (n.name == "picture") {
                face_waiting.clear();
            } else if (n.name != "people") {
                if (n.name.rfind("picture", 0) == 0) {
                    st.sending = -1;
                    trying.clear();
                    trying_frames.clear();
                }
                set_status(why, true, 9);
            }
            break;
        }
        default: break;
        }
    };
    auto update_people = [&] {
        std::vector<std::string> got;
        {
            std::lock_guard<std::mutex> lock(line_in->mutex);
            got.swap(line_in->lines);
        }
        for (const std::string& l : got) hear(model.people_line(l));
        face_worker.poll();
        st.faces = &faces;
        st.portrait = nullptr;
        nativetm::launcher::People& people = model.people();
        const std::string shown = model.shown_person();
        if (shown != shown_before) {
            shown_before = shown;
            shown_since = st.time;
            st.person_note.clear();
        }
        if (people.ready) {
            if (st.time - people_at > (model.category() == Model::kOnline ? 60 : 300)) {
                people_at = st.time;
                tell({"people"});
            }
            // The page of whoever is picked, once the player has stopped on them.
            const auto look_at = [&](const std::string& name, double again) {
                const auto at = seen_at.find(name);
                if (at != seen_at.end() && st.time - at->second < again) return;
                seen_at[name] = st.time;
                tell({"see", name});
            };
            if (!shown.empty() && st.time - shown_since > 0.2) look_at(shown, 60);
            if (model.panel() == Model::Panel::info && model.panel_info() == InfoKind::lobby)
                for (const Lobby::Player& p : model.lobby().players) look_at(p.name, 1e9);
            // Pictures, one at a time: the one on show first, then everyone listed.
            if (!face_waiting.empty() && st.time - face_since > 60) face_waiting.clear();
            const auto fetch_face = [&](const nativetm::launcher::Person* p) {
                if (!p || p->picture.empty() || !face_waiting.empty() || !face_asked.insert(p->picture).second) return;
                face_waiting = p->picture;
                face_since = st.time;
                tell({"picture", p->name, p->picture});
            };
            fetch_face(people.find(shown));
            fetch_face(&people.me);
            if (model.category() == Model::kOnline) {
                for (const auto* list : {&people.all, &people.found})
                    for (const nativetm::launcher::Person& p : *list) fetch_face(&p);
                for (const Lobby::Player& p : model.lobby().players) fetch_face(people.find(p.name));
            }
        }
        if (model.category() != Model::kOnline) return;
        // The large one, moving. Its frames are read off this thread.
        std::string want, file;
        const bool own_page = shown.empty() && model.tab(Model::kOnline) == 2;
        if (own_page && !trying_frames.empty()) {
            want = file = trying_frames;
        } else if (const nativetm::launcher::Person* p = own_page ? &people.me : people.find(shown); p && !p->picture.empty()) {
            want = p->picture;
            const auto at = face_files.find(want);
            if (at != face_files.end()) file = at->second;
        }
        if (!face_worker.busy()) {
            std::string load, is;
            if (!file.empty() && portrait_is != want) load = file, is = want;
            else
                for (const auto& [hash, f] : face_files)
                    if (!faces.count(hash)) { load = f, is = hash; break; }
            if (!load.empty()) {
                struct Loaded { nativetm::Picture frames; Face small; };
                auto l = std::make_shared<Loaded>();
                const bool large = is == want;
                face_worker.start(
                    [l, load](std::string&) {
                        if (!nativetm::load_frames(fs::u8path(load), l->frames) || l->frames.frames.empty()) return false;
                        l->small = face_from(l->frames.frames[0].rgba, l->frames.side, Scene::kFaceSide);
                        return true;
                    },
                    [&, l, is, large, load](bool ok, const std::string&) {
                        if (is != load) faces[is] = l->small;  // empty when it couldn't be read: not tried again
                        if (!large) return;
                        portrait_is = is;
                        portrait_drawn = nullptr;
                        portrait_frames = ok ? std::shared_ptr<nativetm::Picture>(l, &l->frames) : nullptr;
                    });
            }
        }
        if (want.empty() || portrait_is != want || !portrait_frames) return;
        const nativetm::Picture::Frame& f = model.reduce_motion() ? portrait_frames->frames[0] : portrait_frames->at((long long)(st.time * 1000));
        const int side = Scene::portrait_size(tex_w, tex_h);
        if (portrait_drawn != &f || portrait.side != std::min(side, portrait_frames->side)) {
            portrait = face_from(f.rgba, portrait_frames->side, side);
            portrait_drawn = &f;
        }
        st.portrait = &portrait;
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
        static const SDL_DialogFileFilter pictures[] = {
            {"Pictures", "png;jpg;jpeg;gif"},
            {"All files", "*"},
        };
        SDL_ShowOpenFileDialog(
            [](void* user, const char* const* list, int) {
                auto* d = static_cast<DialogResult*>(user);
                std::lock_guard<std::mutex> lock(d->mutex);
                d->path = list && list[0] ? list[0] : "";
                d->ready = true;
            },
            &dialog, window, target == kForPicture ? pictures : filters, 2, nullptr, false);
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
        st.busy = preparing = true;
        st.can_stop = bool(host.stop_prepare);
        set_status("Getting " + title + " ready", false, 0);
        worker.set_status("");
        worker.start(
            [&host, &worker, disc, rebuild, args](std::string& err) {
                return host.prepare(disc, rebuild, args, [&worker](const std::string& line) { worker.set_status(line); },
                                    err);
            },
            [&, title, rebuild](bool ok, const std::string& err) {
                st.busy = preparing = st.can_stop = false;
                st.busy_title.clear();
                st.busy_since = -1;
                if (!ok && err == "stopped") {
                    set_status("Stopped. The parts already built are kept for next time", false, 6);
                    return;
                }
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
        if (r.action == Action::online_leave || (r.action == Action::text_cancelled && naming)) {
            const bool lobby = model.panel() == Model::Panel::info && model.panel_info() == InfoKind::lobby;
            if (!online_busy) {  // it is over: only its page is still open
                if (lobby) model.close_panel();
                return;
            }
            naming = false;
            if (host.cancel_online) host.cancel_online(false);
            set_status(lobby ? "Leaving the lobby" : "Stopping", false, 3);
            return;
        }
        if (r.action == Action::online_name && naming) {
            naming = false;
            if (!model.text_secret() && !model.text_anything()) offered_name = model.text();
            if (host.answer_online) host.answer_online(model.text());
            model.forget_text();
            st.busy_title = "Signing in";
            set_status("One moment", false, 0);
            return;
        }
        switch (r.action) {  // the other players: none of these wait for anything
        case Action::find_text:
            model.people().searching = true;
            tell({"find", model.text()});
            return;
        case Action::person_tie: {
            static const char* const ties[] = {"add", "accept", "remove", "block", "unblock", "report"};
            tell({"tie", ties[std::clamp(r.arg, 0, 5)], model.about()});
            if (r.arg == nativetm::launcher::kAdd) set_status("Friend request sent to " + model.about(), false, 5);
            if (r.arg == nativetm::launcher::kReport) set_status("Reported " + model.about() + ". Block them too if you don't want to hear from them", false, 8);
            return;
        }
        case Action::open_talk:
            st.person_note.clear();
            tell({"talk", model.about()});
            return;
        case Action::send_message: {
            draft = model.text();
            const std::string to = model.about();
            tell({"say", to, draft});
            model.open_talk(to);
            return;
        }
        case Action::play_refuse: {
            auto& waiting = model.people().invites;
            waiting.erase(std::remove(waiting.begin(), waiting.end(), model.about()), waiting.end());
            tell({"no", model.about()});
            return;
        }
        case Action::copy_recovery:
            if (SDL_SetClipboardText(model.recovery().c_str())) set_status("Copied. Paste it somewhere safe", false, 6);
            else set_status("It couldn't be copied, so write it down", true, 8);
            return;
        case Action::choose_picture:
            if (r.arg == 0) {
                open_dialog(kForPicture);
            } else if (r.arg == 1 && !trying.empty()) {
                st.sending = 0;
                tell({"picture-set", trying});
            } else {
                trying.clear();
                trying_frames.clear();
            }
            return;
        case Action::remove_picture: tell({"picture-clear"}); return;
        case Action::see_person: return;  // its page asks for itself
        default: break;
        }
        if (r.action == Action::online_profile || r.action == Action::online_leaderboard) {
            // Fetched in the background; the page keeps what it had until then.
            if (r.action == Action::online_profile) want_profile = true, st.profile_note.clear();
            else {
                const int which = r.arg < 0 ? 0 : 1;
                Model::BoardPage page = model.board(which);
                page.note.clear();
                model.set_board(which, page);
                want_board[which] = true;
            }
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
                set_status("Couldn't open that disc's folder", true, 8);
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
                set_status("Its sounds are still loading", false, 3);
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
                set_status("Still loading this vehicle. Try again in a second", false, 3);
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
            const int to = r.arg;
            if (to < 0 || to >= int(model.games().size()) || !garage || garage->which.id.empty() || model.garage_vehicle() != garage->vehicle) {
                set_status("Still loading this vehicle. Try again in a second", false, 3);
                break;
            }
            std::vector<veh::Import> list = read_imports(to);
            const std::string there = model.games()[size_t(to)].title;
            const bool added = veh::add_import(list, garage->from, garage->which.id);
            if (!added) {
                set_status(garage->which.name + " is in " + there + " already", false, 5);
                break;
            }
            const char* const who[] = {"nobody drives", "player 1 drives", "player 2 drives", veh::is_boss(garage->from, garage->which.id) ? "the bosses drive" : "the computer drives"};
            if (!save_imports(to, list)) break;
            set_status("Added to " + there + ": " + who[int(list.back().driver)] + " it, whichever car they pick", false, 7);
            break;
        }
        case Action::any_vehicle: {
            const int g = r.arg;
            if (g < 0 || g >= int(model.games().size())) break;
            const bool on = !any_rival(g);
            if (!save_imports(g, read_imports(g), on)) break;
            int discs = 0;
            for (const auto& s : model.games()) discs += s.disc_found;
            set_status(!on ? "The computer drives the game's own cars again" : discs > 1 ? "The computer now picks from every game you have" : "Add the other games' discs to get their vehicles too", false, 6);
            break;
        }
        case Action::drive_import:
        case Action::import_special:
        case Action::remove_import: {
            if (!garage || garage->vehicle < 0 || garage->vehicle >= int(garage->imports.size()) || model.garage_vehicle() != garage->vehicle) break;
            std::vector<veh::Import> list = garage->imports;
            if (r.action == Action::remove_import) list.erase(list.begin() + garage->vehicle);
            else if (r.action == Action::import_special)
            {
                const std::vector<veh::Special>& known = veh::import_specials(model.games()[size_t(garage->game)].id);
                list[size_t(garage->vehicle)].special = r.arg >= 0 && r.arg < int(known.size()) ? known[size_t(r.arg)].id : "";
            } else veh::set_driver(list, size_t(garage->vehicle), veh::Driver(r.arg & 3));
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
                    set_status("Still loading this game's numbers", false, 3);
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
                        set_status(err.empty() ? "The update couldn't be installed" : err, true, 12);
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
        case Action::online_sign_out:
        case Action::online_name:
        case Action::online_look: {
            if (!host.run_online) break;
            const Action a = r.action;
            std::vector<std::string> args;
            std::string doing;
            if (a == Action::online_sign_in) {
                using namespace nativetm::launcher;
                if (r.arg == kSignInDiscord || r.arg == kSignInGitHub) {
                    args = {"--sign-in", r.arg == kSignInGitHub ? "github" : "discord"};
                    doing = std::string("Finish signing in in your browser. ") + (st.pad_hints ? "Circle" : "Esc") + " stops waiting.";
                    st.busy_title = std::string("Signing in with ") + (r.arg == kSignInGitHub ? "GitHub" : "Discord");
                } else {
                    if (r.arg == kSignInName) args = {"--sign-in", "name"};
                    else args = {r.arg == kSignUp ? "--sign-up" : "--recover"};
                    doing = "Connecting";
                    st.busy_title = r.arg == kSignUp ? "Your account" : r.arg == kRecover ? "A new password" : "Signing in";
                }
                st.busy_since = st.time;
            } else if (a == Action::online_sign_out) {
                args = {"--sign-out"};
                doing = "Signing out";
            } else {
                static const char* const kinds[] = {"icon=", "colour=", "title="};
                args = {"--profile-set", a == Action::online_name ? "name=" + model.text() : kinds[(r.arg / 1000) % 3] + std::to_string(r.arg % 1000)};
                doing = "Saving your profile";
            }
            {
                std::lock_guard<std::mutex> lock(feed->mutex);
                feed->lines.clear();
                feed->error.clear();
                feed->asked = nativetm::launcher::Asked::nothing;
                feed->recovery.clear();
            }
            offered_name.clear();
            naming = false;
            if (host.begin_online) host.begin_online();
            online_busy = st.busy = true;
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
                            if (const auto what = nativetm::launcher::asked_for(l); what != nativetm::launcher::Asked::nothing) feed->asked = what;
                            if (const std::string code = nativetm::launcher::recovery_code(l); !code.empty()) feed->recovery = code;
                        },
                        false, err);
                    if (code != 0 && err.empty()) {
                        std::lock_guard<std::mutex> lock(feed->mutex);
                        err = feed->error;
                    }
                    return code == 0;
                },
                [&, a](bool ok, const std::string& err) {
                    online_busy = st.busy = false;
                    st.busy_title.clear();
                    st.busy_since = -1;
                    if (naming) model.close_panel();  // the server went away while the player was typing
                    naming = false;
                    OnlineProfile p;
                    std::string code;
                    {
                        std::lock_guard<std::mutex> lock(feed->mutex);
                        code.swap(feed->recovery);
                        if (ok) read_profile(feed->lines, p);
                    }
                    refresh_online();
                    // The open line signs in again, as whoever this is now.
                    if (ok && a != Action::online_look && host.stop_people) host.stop_people();
                    if (!ok) {
                        // Stopped by the player: there is no error to show.
                        set_status(err.empty() ? (a == Action::online_sign_in ? "Not signed in" : "Stopped") : err, !err.empty(), 10);
                        return;
                    }
                    if (!p.name.empty() && a != Action::online_sign_out) model.set_profile(&p);
                    want_profile = p.name.empty();
                    if (!code.empty()) model.show_recovery(code);
                    if (a != Action::online_look) want_board[0] = want_board[1] = true;
                    set_status(a == Action::online_sign_in    ? "Signed in" + (p.name.empty() ? std::string() : " as " + p.name)
                               : a == Action::online_sign_out ? std::string("Signed out")
                                                              : std::string("Saved"),
                               false, 5);
                });
            break;
        }
        case Action::play_with:
        case Action::play_join:
        case Action::online_ranked: {
            if (!host.run_ranked) break;
            std::vector<std::string> way;  // a friendly match, by invitation
            if (r.action != Action::online_ranked) way = {r.action == Action::play_with ? "--invite" : "--join", model.about()};
            if (r.action == Action::play_join) {
                auto& waiting = model.people().invites;
                waiting.erase(std::remove(waiting.begin(), waiting.end(), model.about()), waiting.end());
            }
            std::vector<std::string> discs;
            for (const GameSlot& g : model.games())
                if (!g.disc.empty() && g.disc_found) discs.push_back(g.disc);
            const std::vector<std::string> args = model.game_args();
            {
                std::lock_guard<std::mutex> lock(feed->mutex);
                feed->lobby = Lobby{};
                feed->lobby.me = model.profile() ? model.profile()->name : model.people().me.name;
                feed->lobby.friendly = !way.empty();
                if (!way.empty()) feed->lobby.waiting_for = way[1];
                feed->error.clear();
                feed->lobby_changed = false;
                model.set_lobby(feed->lobby);
            }
            model.open_info(InfoKind::lobby);
            if (host.begin_online) host.begin_online();
            online_busy = st.busy = true;
            set_status("Checking your discs", false, 0);
            worker.set_status("");
            worker.start(
                [&host, &worker, feed, discs, args, way](std::string& err) {
                    const int code = host.run_ranked(
                        discs, args, way, [&worker](const std::string& l) { worker.set_status(l); },
                        [feed](const std::string& l) {
                            std::lock_guard<std::mutex> lock(feed->mutex);
                            if (const std::string t = ranked_text(l); !t.empty()) {
                                lobby_line(feed->lobby, t);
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
                [&](bool ok, const std::string& err) {
                    online_busy = st.busy = false;
                    want_profile = want_board[0] = want_board[1] = true;  // the match changed them
                    seen_at.clear();
                    bool finished;
                    {
                        std::lock_guard<std::mutex> lock(feed->mutex);
                        model.set_lobby(feed->lobby);
                        finished = feed->lobby.stage == Lobby::Stage::finished;
                    }
                    // How it ended stays up until the player closes it.
                    if (!finished && model.panel() == Model::Panel::info && model.panel_info() == InfoKind::lobby) model.close_panel();
                    if (!ok && !err.empty()) set_status(err, true, 10);
                    else set_status(finished ? "" : "Left the lobby", false, finished ? 0.1 : 5);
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
    // Checks once when the menu opens, then every hour while it stays open.
    const double kRecheckSecs = 3600;
    double next_check = kRecheckSecs;
    auto start_check = [&] {
        check = std::make_shared<UpdateCheck>();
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
    };
    if (host.check_update && !model.updates_off())
        start_check();
    else
        check->done = true;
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
            // Changing a button: the next key or pad press is the new one.
            if (model.capturing() && model.panel() == Model::Panel::info) {
                const bool keys_page = model.panel_info() == InfoKind::keyboard;
                bool taken = false;
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                    taken = true;
                    if (e.key.scancode == SDL_SCANCODE_ESCAPE) model.cancel_capture();
                    else if (keys_page) model.bind_key(int(e.key.scancode));
                } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                    taken = true;
                    if (!keys_page && e.gbutton.button < PAD_GP_COUNT) model.bind_pad(int(e.gbutton.button));
                } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && !keys_page && e.gaxis.value > 16000 &&
                           (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
                    taken = true;
                    model.bind_pad(e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? PAD_GP_LEFT_TRIGGER : PAD_GP_RIGHT_TRIGGER);
                } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    taken = true;
                    model.cancel_capture();
                }
                if (taken) {
                    if (!model.capturing()) save();
                    continue;
                }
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
                if (is_picture_file(path)) {
                    if (model.panel() == Model::Panel::none && model.online().signed_in) {
                        model.point(Model::kOnline, -1);
                        model.set_tab(Model::kOnline, 2);
                    }
                    try_picture(path);
                } else if (worker.busy())
                    set_status("Hang on, a game is still being set up", false, 4);
                else if (fs::is_directory(path, ec))
                    set_status("That's a folder. Drop the disc image itself", true, 6);
                else
                    take_disc(path, -1);
                break;
            }
            case SDL_EVENT_KEY_DOWN: {
                st.pad_hints = false;
                const SDL_Keycode k = e.key.key;
                if (model.panel() == Model::Panel::text) {
                    // Typing: letters are letters here, not shortcuts.
                    if (k == SDLK_ESCAPE) {
                        if (!e.key.repeat) handle(key(Input::back));
                    } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
                        if (!e.key.repeat) handle(model.finish_text());
                    } else if (k == SDLK_BACKSPACE) {
                        model.input(Input::options);
                    } else if (k == SDLK_V && (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
                        if (char* pasted = SDL_GetClipboardText()) {
                            model.type_text(pasted);
                            SDL_free(pasted);
                        }
                    }
                    break;
                }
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
            case SDL_EVENT_TEXT_INPUT:
                if (e.text.text) model.type_text(e.text.text);
                break;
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
                    model.hover_vehicle(over && !over->tile && over->category == Model::kMods ? over->item : -1);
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
            // Through the player's own bindings, as the games will read them.
            const PadBindings& binds = model.bindings();
            static const unsigned to_lit[16] = {button::select, button::l3,  button::r3,    button::start,
                                                button::up,     button::right, button::down, button::left,
                                                button::l2,     button::r2,  button::l1,    button::r1,
                                                button::triangle, button::circle, button::cross, button::square};
            unsigned ps = 0;
            if (SDL_GetKeyboardFocus() == window) {
                int n = 0;
                const bool* keys = SDL_GetKeyboardState(&n);
                uint8_t k[PAD_KEY_COUNT] = {};
                for (int i = 0; i < n && i < PAD_KEY_COUNT; ++i) k[i] = keys[i] ? 1 : 0;
                ps |= pad_buttons_bound_keys(k, &binds);
            }
            for (SDL_Gamepad* p : pads) {
                uint8_t b[PAD_GP_COUNT];
                for (int i = 0; i < PAD_GP_COUNT; ++i) b[i] = SDL_GetGamepadButton(p, SDL_GamepadButton(i)) ? 1 : 0;
                ps |= pad_buttons_bound_gamepad(b, SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFT_TRIGGER),
                                                SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER), &binds);
            }
            unsigned held = 0;
            for (int q = 0; q < 16; ++q)
                if ((ps >> q) & 1u) held |= to_lit[q];
            st.held = held;
            // Waiting for a new key or button gives up after six seconds, so
            // a pad alone can always back out.
            if (!model.capturing()) capture_since = -1;
            else if (capture_since < 0) capture_since = st.time;
            else if (st.time - capture_since > 6.0) model.cancel_capture();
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
            if (ready && !path.empty()) target == kForPicture ? try_picture(path) : take_disc(path, target);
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
        } else if (!update_found && st.time >= next_check) {
            next_check = st.time + kRecheckSecs;
            if (host.check_update && !model.updates_off()) {
                check_seen = false;
                start_check();
            }
        }

        worker.poll();
        {
            std::lock_guard<std::mutex> lock(feed->mutex);
            if (feed->lobby_changed) {
                feed->lobby_changed = false;
                if (feed->lobby.me.empty() && model.profile()) feed->lobby.me = model.profile()->name;
                model.set_lobby(feed->lobby);
            }
            using nativetm::launcher::Asked;
            if (const Asked what = feed->asked; what != Asked::nothing && online_busy) {
                feed->asked = Asked::nothing;
                naming = true;
                st.busy_title.clear();
                st.busy_since = st.time;
                switch (what) {
                case Asked::name: model.ask_text("Your name", "The one your account has.", offered_name, 3, 16, Action::online_name); break;
                case Asked::password: model.ask_text("Your password", "For " + offered_name + ".", "", 1, 128, Action::online_name, true); break;
                case Asked::new_password:
                    model.ask_text("Choose a password", "8 letters or more. Anything goes, spaces too.", "", 8, 128, Action::online_name, true);
                    break;
                case Asked::password_again: model.ask_text("Once more", "Type the same password again.", "", 1, 128, Action::online_name, true); break;
                case Asked::recovery:
                    model.ask_text("Your recovery code", "The 16 letters and digits you got with your account.", "", 16, 40, Action::online_name, true);
                    break;
                default:
                    model.ask_text("Choose your name", "3 to 16 letters, digits, spaces, - and _. Everyone online sees it.", offered_name, 3, 16,
                                   Action::online_name);
                }
                if (what == Asked::password || what == Asked::new_password || what == Asked::password_again) model.set_text_secret();
                model.set_text_note(feed->error);  // why the last answer wasn't taken
                feed->error.clear();
                st.status.clear();
            }
        }
        // The system's own typing (dead keys, an on-screen keyboard) is on only while a name is typed.
        if ((model.panel() == Model::Panel::text) != SDL_TextInputActive(window)) {
            if (model.panel() == Model::Panel::text) SDL_StartTextInput(window);
            else SDL_StopTextInput(window);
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
            {
                // What was changed in the in-game menu stays changed.
                const fs::path changes = host.data_dir / "ingame-settings.txt";
                std::error_code ec;
                if (fs::exists(changes, ec)) {
                    model.apply_changes(read_file(changes));
                    fs::remove(changes, ec);
                    if (model.dirty()) save();
                }
            }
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
        update_shelf();
        update_hero(std::clamp(st.time - garage_drawn, 0.0, 0.1));
        update_online();
        update_people();
        model.set_talk_reach(scene.talk_reach());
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
    line_in->stop = true;
    if (line_in->thread.joinable()) {
        // Again and again: it may be starting one just now.
        while (!line_in->ended) {
            if (host.stop_people) host.stop_people();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        line_in->thread.join();
    }
    if (host.cancel_online) {  // nothing online is worth waiting for once the menu is closing
        if (online_busy) host.cancel_online(false);
        if (quiet.busy()) host.cancel_online(true);
    }
    if (worker.busy()) {
        // A build under way is stopped; an update is left to finish.
        SDL_HideWindow(window);
        if (preparing && host.stop_prepare) host.stop_prepare();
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
