// Starting apps through a command of the user's choice (launchWrapper: "app2unit --", "uwsm app --", "systemd-run --user --scope"...),
// so each app runs in a unit of its own instead of as a child of the shell. Empty: apps start as upstream starts them.
// launchWrapperArg picks what the wrapper gets: the program of the desktop entry ("command", any wrapper understands it) or the entry's
// id ("desktop": app2unit and uwsm read the entry themselves, Terminal=true included).
// Part of main.cpp: included at the end, inside its anonymous namespace.

bool bloomLaunchApp(const std::string& desktopId, const std::string& exec, bool terminal) {
    const std::string& wrapper = bloomGet("launchWrapper");
    if (wrapper.find_first_not_of(" \t") == std::string::npos) return false;
    auto quote = [](const std::string& s) {
        std::string out = "'";
        for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
        return out + "'";
    };
    std::string line = "exec " + wrapper + " ";
    if (bloomGet("launchWrapperArg") == "desktop" && !desktopId.empty()) {
        const bool hasExt = desktopId.size() > 8 && desktopId.compare(desktopId.size() - 8, 8, ".desktop") == 0;
        line += quote(hasExt ? desktopId : desktopId + ".desktop");
    } else {
        if (exec.empty()) return false;  // (nothing to run: upstream's gtk-launch takes it)
        const std::string cmd = stripFieldCodes(exec);
        line += terminal ? quote(g_bloomTerminal) + " -e sh -c " + quote(cmd) : cmd;  // (Exec is a command line: the shell splits it)
    }
    runDetached({"sh", "-c", line.c_str()});
    return true;
}
