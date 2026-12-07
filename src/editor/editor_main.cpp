#include "editor/EditorApp.hpp"
#include <string>

int main(int argc, char** argv) {
    std::string initialPath;
    if (argc > 1) {
        initialPath = argv[1];
    }

    mega::EditorApp app;
    if (!app.init(initialPath)) {
        return 1;
    }
    return app.run();
}
