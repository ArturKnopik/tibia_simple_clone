#include "Core/Paths.h"
#include "EditorApp.h"

#include <optional>
#include <string>

int main(int argc, char** argv)
{
	std::string file, screenshot;
	std::optional<std::string> assetCreatorImage; // --asset-creator [Assets/... image]
	for (int i = 1; i < argc; ++i) {
		std::string argument = argv[i];
		if (argument == "--screenshot" && i + 1 < argc) {
			screenshot = argv[++i];
		} else if (argument == "--asset-creator") {
			assetCreatorImage = (i + 1 < argc && argv[i + 1][0] != '-') ? argv[++i] : "";
		} else {
			file = argument;
		}
	}
	g2d::EditorApp app(g2d::findDataRoot(argv[0]));
	if (assetCreatorImage) {
		app.openAssetCreatorAtStart(*assetCreatorImage);
	}
	return app.run(file, screenshot);
}
