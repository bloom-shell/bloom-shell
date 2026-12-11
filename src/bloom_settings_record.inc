// The recorder row of System > Recording (bloom_record.inc in the shell): GPU Screen Recorder is offered only when it is on PATH.
// Part of settings.cpp: included before makePages(), which calls it on the finished pages.

void bloomRecorderOptions(std::vector<Page>& pages) {
    const char* path = std::getenv("PATH");
    std::stringstream dirs(path ? path : "");
    for (std::string dir; std::getline(dirs, dir, ':');)
        if (!dir.empty() && access((dir + "/gpu-screen-recorder").c_str(), X_OK) == 0) return;
    for (auto& pg : pages)
        for (auto& r : pg.rows)
            if (r.key == "recordBackend") std::erase_if(r.opts, [](const auto& o) { return o.first == "gpu-screen-recorder"; });
}
