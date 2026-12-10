#pragma once
#include "Gui/Widget.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

namespace g2d::gui {

struct LayoutError : std::runtime_error
{
	using std::runtime_error::runtime_error;
};

// Creates widgets by type name and builds whole widget trees from JSON, so screens can be described as data
// and custom widget types can be plugged in:
//
//   factory.registerType<MiniMap>("MiniMap");                       // default-constructible type
//   factory.registerType("Gauge", [](const json& s) {               // type with its own properties
//       return std::make_unique<Gauge>(s.value("max", 100));
//   });
//   factory.build(gui.root(), json::parse(R"({"type": "Window", "title": "Map", "size": [200, 220],
//                                            "children": [{"type": "MiniMap", "id": "map", ...}]})"));
//   gui.root().findAs<MiniMap>("map")->...;
//
// Common properties of every widget: type, id, position [x,y], size [w,h], anchor ("TopLeft".."BottomRight")
// with offset [x,y], fill (fill the parent), visible, enabled, transparent (clicks pass through), children [...].
// The built-in types and their own properties are listed in Gui/README.md.
class WidgetFactory
{
public:
	using json = nlohmann::json;
	using Creator = std::function<std::unique_ptr<Widget>(const json& specification)>;

	WidgetFactory(); // registers the built-in widget types

	void registerType(std::string name, Creator creator);
	template <class T>
	void registerType(std::string name)
	{
		registerType(std::move(name), [](const json&) { return std::make_unique<T>(); });
	}
	bool hasType(std::string_view name) const;

	// Builds `spec` with its children and adds it to `parent`. A JSON array builds every element.
	// Throws LayoutError on an unknown type or a malformed spec; nothing is added to `parent` then.
	Widget& build(Widget& parent, const json& specification) const;
	Widget& buildFromFile(Widget& parent, const std::filesystem::path& file) const;

	// Sets the common properties (used by build; also handy for widgets created in code).
	static void applyCommon(Widget& widget, const json& specification);

private:
	std::unique_ptr<Widget> create(const json& specification) const;
	void registerBuiltins();
	void registerTextWidgets();
	void registerInputWidgets();
	void registerContainers();

	std::unordered_map<std::string, Creator> m_creators;
};

} // namespace g2d::gui
