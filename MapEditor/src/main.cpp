#include "Core/Paths.h"
#include "EditorApp.h"

#include <string>

int main(int argc, char** argv)
{
	std::string file, screenshot;
	for (int i = 1; i < argc; ++i) {
		std::string argument = argv[i];
		if (argument == "--screenshot" && i + 1 < argc) {
			screenshot = argv[++i];
		} else {
			file = argument;
		}
	}
	g2d::EditorApp app(g2d::findDataRoot(argv[0]));
	return app.run(file, screenshot);
}
