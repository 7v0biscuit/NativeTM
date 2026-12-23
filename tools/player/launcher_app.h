// The XMB menu NativeTM opens when started without a disc: the window, input
// and the work it hands back to the player (identify a disc, build a game,
// start it). The menu itself, its drawing and its settings are in
// src/launcher.
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "garage.h"
#include "model.h"
#include "update.h"

struct LauncherHost {
    std::filesystem::path data_dir;  // launcher.ini, memory cards
    std::string last_disc;           // the disc played last, from before the menu existed
    bool windows = false;

    // The boot executable a disc names, or "" with err set.
    std::function<std::string(const std::string& disc, std::string& err)> identify;
    // Gets a game ready to start: reads it from the disc and builds it. Runs on
    // a worker thread; status may be called with progress lines.
    std::function<bool(const std::string& disc, bool rebuild, const std::vector<std::string>& args,
                       const std::function<void(const std::string&)>& status, std::string& err)>
        prepare;
    // Stops prepare() where it is; what was built before stays.
    std::function<void()> stop_prepare;
    // Starts the game prepared last and waits for it to close. Returns its exit
    // code, or -1 with err set.
    std::function<int(std::string& err)> play;
    // The numbers a stats mod can change in the game on this disc, as the disc
    // has them. Runs on a worker thread.
    std::function<std::vector<nativetm::vehicles::NamedNumber>(const std::string& game_id, const std::string& disc)>
        stat_numbers;
    // A file from the disc, or the player's replacement for it.
    std::function<bool(const std::string& game_id, const std::string& disc, const std::string& path,
                       std::vector<uint8_t>& out)>
        vehicle_file;

    // Checks the compiler works. Runs on a worker thread.
    std::function<bool(std::string& err)> self_test;

    // The auto updater. version is this build's ("dev" from source). check
    // runs on its own thread; install on the worker thread; restart starts
    // the new copy once the menu has closed.
    std::string version = "dev";
    std::function<bool(nativetm::launcher::update::Release& found, std::string& err)> check_update;
    std::function<bool(const nativetm::launcher::update::Release& release,
                       const std::function<void(const std::string&)>& status, std::string& err)>
        install_update;
    std::function<bool(std::string& err)> restart;

    // Online. online_available: this build has a NativeTM server set up.
    // online_signed_in and ranked_open are quick checks on this PC.
    bool online_available = false;
    std::function<bool()> online_signed_in;
    std::function<bool(const std::string& game_id)> ranked_open;
    // Runs an online command (NativeTM with these options) and passes each
    // line it prints to line. Runs on a worker thread. Returns its exit
    // code, or -1 with err set. quiet: in the background, beside another one.
    std::function<int(const std::vector<std::string>& args, const std::function<void(const std::string&)>& line,
                      bool quiet, std::string& err)>
        run_online;
    // Gets every game among discs that ranked play is open for ready, then
    // runs the ranked queue the way run_online runs a command. Runs on the
    // worker thread. way: empty, or --invite or --join and the other
    // player's name, for a friendly match.
    std::function<int(const std::vector<std::string>& discs, const std::vector<std::string>& args,
                      const std::vector<std::string>& way,
                      const std::function<void(const std::string&)>& status,
                      const std::function<void(const std::string&)>& line, std::string& err)>
        run_ranked;
    // The line to the server the menu keeps open for friends, messages and
    // pictures (src/people/agent.h). run_people runs it on a thread of its own
    // and returns when it ends; the others may be called while it runs.
    std::function<int(const std::function<void(const std::string&)>& line, std::string& err)> run_people;
    std::function<void(const std::string& request)> tell_people;
    std::function<void()> stop_people;
    // Before each online command that isn't quiet, from the menu's thread, so
    // stopping it counts from then on.
    std::function<void()> begin_online;
    // Stops the online command that is running, or being got ready.
    std::function<void(bool quiet)> cancel_online;
    // Answers the running command's question (the new account's name).
    std::function<void(const std::string& text)> answer_online;
    // What each level gives a profile, lowest first.
    std::vector<nativetm::launcher::OnlineState::Unlock> unlocks;
};

// Shows the menu until the player quits. Returns the exit code, or -1 when the
// menu could not open at all.
int run_launcher(const LauncherHost& host);
