#include <string>

#include "Core/Paths.h"
#include "EditorApp.h"

int main(int argc, char** argv) {
    std::string file, screenshot;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--screenshot" && i + 1 < argc) {
            screenshot = argv[++i];
        } else {
            file = a;
        }
    }
    g2d::EditorApp app(g2d::findDataRoot(argv[0]));
    return app.run(file, screenshot);
}
