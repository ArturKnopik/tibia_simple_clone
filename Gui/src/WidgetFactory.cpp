#include "Gui/WidgetFactory.h"

#include "Gui/Widgets.h"

#include <array>
#include <fstream>

namespace g2d::gui {

namespace {

using json = nlohmann::json;

constexpr std::array<std::string_view, 9> ANCHOR_NAMES = {"TopLeft", "Top",        "TopRight", "Left",       "Center",
                                                          "Right",   "BottomLeft", "Bottom",   "BottomRight"};

sf::Vector2f vectorFrom(const json& specification, const char* key, sf::Vector2f fallback = {})
{
	const auto found = specification.find(key);
	if (found == specification.end()) {
		return fallback;
	}
	if (!found->is_array() || found->size() != 2 || !(*found)[0].is_number() || !(*found)[1].is_number()) {
		throw LayoutError(std::string("'") + key + "' must be [x, y]");
	}
	return {(*found)[0].get<float>(), (*found)[1].get<float>()};
}

Anchor anchorFrom(const std::string& name)
{
	for (size_t i = 0; i < ANCHOR_NAMES.size(); ++i) {
		if (ANCHOR_NAMES[i] == name) {
			return Anchor(i);
		}
	}
	throw LayoutError("unknown anchor '" + name + "'");
}

Align alignFrom(const std::string& name)
{
	if (name == "center") {
		return Align::Center;
	}
	if (name == "right") {
		return Align::Right;
	}
	return Align::Left;
}

PanelStyle panelStyleFrom(const std::string& name)
{
	if (name == "sunken") {
		return PanelStyle::Sunken;
	}
	if (name == "flat") {
		return PanelStyle::Flat;
	}
	if (name == "none") {
		return PanelStyle::None;
	}
	return PanelStyle::Raised;
}

std::optional<sf::Color> colorFrom(const json& specification, const char* key)
{
	const auto found = specification.find(key);
	if (found == specification.end()) {
		return std::nullopt;
	}
	if (!found->is_array() || found->size() < 3) {
		throw LayoutError(std::string("'") + key + "' must be [r, g, b] or [r, g, b, a]");
	}
	const auto components = found->get<std::vector<int>>();
	return sf::Color(uint8_t(components[0]), uint8_t(components[1]), uint8_t(components[2]),
	                 uint8_t(components.size() > 3 ? components[3] : 255));
}

std::string text(const json& specification, const char* key = "text")
{
	return specification.value(key, std::string());
}

} // namespace

WidgetFactory::WidgetFactory() { registerBuiltins(); }

void WidgetFactory::registerType(std::string name, Creator creator)
{
	m_creators[std::move(name)] = std::move(creator);
}

bool WidgetFactory::hasType(std::string_view name) const { return m_creators.contains(std::string(name)); }

// ------------------------------------------------------------------ built-in types

void WidgetFactory::registerBuiltins()
{
	registerType<Widget>("Widget");
	registerTextWidgets();
	registerInputWidgets();
	registerContainers();
}

void WidgetFactory::registerTextWidgets()
{
	registerType("Label", [](const json& specification) {
		auto widget =
		    std::make_unique<Label>(text(specification), alignFrom(specification.value("align", std::string("left"))));
		widget->setTextSize(specification.value("textSize", 0u));
		widget->setColor(colorFrom(specification, "color"));
		return widget;
	});
	registerType("ProgressBar", [](const json& specification) {
		auto widget = std::make_unique<ProgressBar>(colorFrom(specification, "color").value_or(sf::Color(190, 30, 30)));
		widget->setValue(specification.value("value", 0.f));
		widget->setText(text(specification));
		return widget;
	});
	registerType("TextLog", [](const json& specification) {
		auto widget = std::make_unique<TextLog>();
		widget->setMaxLines(specification.value("maxLines", size_t(200)));
		return widget;
	});
}

void WidgetFactory::registerInputWidgets()
{
	registerType("Button", [](const json& specification) { return std::make_unique<Button>(text(specification)); });
	registerType("CheckBox", [](const json& specification) {
		return std::make_unique<CheckBox>(text(specification), specification.value("checked", false));
	});
	registerType("TextBox", [](const json& specification) {
		auto widget = std::make_unique<TextBox>();
		widget->setMaxLength(specification.value("maxLength", size_t(256)));
		widget->setPassword(specification.value("password", false));
		widget->setPlaceholder(text(specification, "placeholder"));
		widget->setText(text(specification));
		return widget;
	});
	registerType("Slider", [](const json& specification) {
		return std::make_unique<Slider>(specification.value("min", 0.f), specification.value("max", 1.f),
		                                specification.value("step", 0.f), specification.value("value", 0.f));
	});
	registerType("LabeledSlider", [](const json& specification) {
		return std::make_unique<LabeledSlider>(text(specification), specification.value("min", 0.f),
		                                       specification.value("max", 1.f), specification.value("step", 0.f),
		                                       specification.value("value", 0.f),
		                                       specification.value("labelWidth", 130.f));
	});
	registerType("ItemSlot", [](const json& specification) {
		return std::make_unique<ItemSlot>(specification.value("index", size_t(0)));
	});
	registerType("ItemGrid", [](const json& specification) {
		return std::make_unique<ItemGrid>(specification.value("slots", size_t(1)),
		                                  specification.value("columns", size_t(1)),
		                                  specification.value("slotSize", ItemSlot::DEFAULT_SIZE),
		                                  specification.value("spacing", ItemGrid::DEFAULT_SPACING));
	});
}

void WidgetFactory::registerContainers()
{
	registerType("Panel", [](const json& specification) {
		auto widget = std::make_unique<Panel>(panelStyleFrom(specification.value("style", std::string("raised"))));
		widget->setColor(colorFrom(specification, "color"));
		return widget;
	});
	registerType("Column", [](const json& specification) {
		return std::make_unique<Column>(specification.value("spacing", 4.f), specification.value("padding", 0.f));
	});
	registerType("Window", [](const json& specification) {
		auto widget = std::make_unique<Window>(text(specification, "title"), specification.value("closable", false));
		widget->setDraggable(specification.value("draggable", true));
		return widget;
	});
}

// ------------------------------------------------------------------ building

void WidgetFactory::applyCommon(Widget& widget, const json& specification)
{
	if (specification.contains("id")) {
		widget.setId(specification.at("id").get<std::string>());
	}
	if (specification.contains("size")) {
		widget.setSize(vectorFrom(specification, "size"));
	}
	if (specification.contains("position")) {
		widget.setPosition(vectorFrom(specification, "position"));
	}
	if (specification.contains("anchor")) {
		widget.setAnchor(anchorFrom(specification.at("anchor").get<std::string>()),
		                 vectorFrom(specification, "offset"));
	}
	widget.setFillParent(specification.value("fill", false));
	widget.setVisible(specification.value("visible", true));
	widget.setEnabled(specification.value("enabled", true));
	if (specification.contains("transparent")) {
		widget.setMouseTransparent(specification.at("transparent").get<bool>());
	}
}

std::unique_ptr<Widget> WidgetFactory::create(const json& specification) const
{
	if (!specification.is_object()) {
		throw LayoutError("a widget spec must be a JSON object");
	}
	const std::string type = specification.value("type", std::string());
	const auto found = m_creators.find(type);
	if (found == m_creators.end()) {
		throw LayoutError("unknown widget type '" + type + "'");
	}
	std::unique_ptr<Widget> widget = found->second(specification);
	applyCommon(*widget, specification);
	for (const json& child : specification.value("children", json::array())) {
		widget->adopt(create(child));
	}
	return widget;
}

Widget& WidgetFactory::build(Widget& parent, const json& specification) const
{
	try {
		if (!specification.is_array()) {
			return parent.adopt(create(specification));
		}
		std::vector<std::unique_ptr<Widget>> built;
		for (const json& childSpecification : specification) {
			built.push_back(create(childSpecification));
		}
		for (auto& widget : built) {
			parent.adopt(std::move(widget));
		}
		return parent;
	} catch (const nlohmann::json::exception& exception) {
		throw LayoutError(exception.what());
	}
}

Widget& WidgetFactory::buildFromFile(Widget& parent, const std::filesystem::path& file) const
{
	std::ifstream in(file);
	if (!in) {
		throw LayoutError("cannot open " + file.string());
	}
	const json specification = json::parse(in, nullptr, false);
	if (specification.is_discarded()) {
		throw LayoutError("invalid JSON in " + file.string());
	}
	return build(parent, specification);
}

} // namespace g2d::gui
