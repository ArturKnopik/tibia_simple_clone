#include "Core/Log.h"
#include "Core/Paths.h"
#include "GameClient.h"

#include <cstdlib>
#include <string>

namespace {

// Options with a value: --host --port --login (alias --email) --password --screenshot --script. Returns false when
// unknown.
bool readValueOption(g2d::ClientOptions& options, const std::string& name, const char* value)
{
	if (name == "--host") {
		options.host = value;
	} else if (name == "--port") {
		options.port = static_cast<uint16_t>(std::atoi(value));
	} else if (name == "--login" || name == "--email") {
		options.login = value;
	} else if (name == "--password") {
		options.password = value;
	} else if (name == "--screenshot") {
		options.screenshot = value;
	} else if (name == "--script") {
		options.script = value;
	} else {
		return false;
	}
	return true;
}

g2d::ClientOptions parseOptions(int argc, char** argv)
{
	g2d::ClientOptions options;
	options.root = g2d::findDataRoot(argv[0]);
	for (int i = 1; i < argc; ++i) {
		const std::string argument = argv[i];
		if (argument == "--autologin") {
			options.autoLogin = true;
		} else if (argument == "--debug") {
			options.debug = true;
		} else if (i + 1 < argc && readValueOption(options, argument, argv[i + 1])) {
			++i;
		}
	}
	return options;
}

} // namespace

int main(int argc, char** argv)
{
	const g2d::ClientOptions options = parseOptions(argc, argv);
	// Release builds have no console window, so the log always goes to a file as well.
	g2d::log::setFile(options.root / "client.log");
	g2d::GameClient client(options);
	return client.run();
}
