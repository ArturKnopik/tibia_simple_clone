#include "Gui/WidgetFactory.h"

#include <array>
#include <fstream>

#include "Gui/Widgets.h"

namespace g2d::gui {

namespace {

using json = nlohmann::json;

constexpr std::array<std::string_view, 9> ANCHOR_NAMES = {"TopLeft", "Top",        "TopRight", "Left",       "Center",
                                                          "Right",   "BottomLeft", "Bottom",   "BottomRight"};

sf::Vector2f vec(const json& spec, const char* key, sf::Vector2f fallback = {}) {
    const auto it = spec.find(key);
    if (it == spec.end()) {
        return fallback;
    }
    if (!it->is_array() || it->size() != 2 || !(*it)[0].is_number() || !(*it)[1].is_number()) {
        throw LayoutError(std::string("'") + key + "' must be [x, y]");
    }
    return {(*it)[0].get<float>(), (*it)[1].get<float>()};
}

Anchor anchorFrom(const std::string& name) {
    for (size_t i = 0; i < ANCHOR_NAMES.size(); ++i) {
        if (ANCHOR_NAMES[i] == name) {
            return Anchor(i);
        }
    }
    throw LayoutError("unknown anchor '" + name + "'");
}

Align alignFrom(const std::string& name) {
    if (name == "center") {
        return Align::Center;
    }
    if (name == "right") {
        return Align::Right;
    }
    return Align::Left;
}

PanelStyle panelStyleFrom(const std::string& name) {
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

std::optional<sf::Color> colorFrom(const json& spec, const char* key) {
    const auto it = spec.find(key);
    if (it == spec.end()) {
        return std::nullopt;
    }
    if (!it->is_array() || it->size() < 3) {
        throw LayoutError(std::string("'") + key + "' must be [r, g, b] or [r, g, b, a]");
    }
    const auto c = it->get<std::vector<int>>();
    return sf::Color(uint8_t(c[0]), uint8_t(c[1]), uint8_t(c[2]), uint8_t(c.size() > 3 ? c[3] : 255));
}

std::string text(const json& spec, const char* key = "text") {
    return spec.value(key, std::string());
}

}  // namespace

WidgetFactory::WidgetFactory() {
    registerBuiltins();
}

void WidgetFactory::registerType(std::string name, Creator creator) {
    creators_[std::move(name)] = std::move(creator);
}

bool WidgetFactory::hasType(std::string_view name) const {
    return creators_.contains(std::string(name));
}

// ------------------------------------------------------------------ built-in types

void WidgetFactory::registerBuiltins() {
    registerType<Widget>("Widget");
    registerTextWidgets();
    registerInputWidgets();
    registerContainers();
}

void WidgetFactory::registerTextWidgets() {
    registerType("Label", [](const json& s) {
        auto w = std::make_unique<Label>(text(s), alignFrom(s.value("align", std::string("left"))));
        w->setTextSize(s.value("textSize", 0u));
        w->setColor(colorFrom(s, "color"));
        return w;
    });
    registerType("ProgressBar", [](const json& s) {
        auto w = std::make_unique<ProgressBar>(colorFrom(s, "color").value_or(sf::Color(190, 30, 30)));
        w->setValue(s.value("value", 0.f));
        w->setText(text(s));
        return w;
    });
    registerType("TextLog", [](const json& s) {
        auto w = std::make_unique<TextLog>();
        w->setMaxLines(s.value("maxLines", size_t(200)));
        return w;
    });
}

void WidgetFactory::registerInputWidgets() {
    registerType("Button", [](const json& s) { return std::make_unique<Button>(text(s)); });
    registerType("CheckBox", [](const json& s) { return std::make_unique<CheckBox>(text(s), s.value("checked", false)); });
    registerType("TextBox", [](const json& s) {
        auto w = std::make_unique<TextBox>();
        w->setMaxLength(s.value("maxLength", size_t(256)));
        w->setPassword(s.value("password", false));
        w->setPlaceholder(text(s, "placeholder"));
        w->setText(text(s));
        return w;
    });
    registerType("Slider", [](const json& s) {
        return std::make_unique<Slider>(s.value("min", 0.f), s.value("max", 1.f), s.value("step", 0.f), s.value("value", 0.f));
    });
    registerType("LabeledSlider", [](const json& s) {
        return std::make_unique<LabeledSlider>(text(s), s.value("min", 0.f), s.value("max", 1.f), s.value("step", 0.f),
                                               s.value("value", 0.f), s.value("labelWidth", 130.f));
    });
}

void WidgetFactory::registerContainers() {
    registerType("Panel", [](const json& s) {
        auto w = std::make_unique<Panel>(panelStyleFrom(s.value("style", std::string("raised"))));
        w->setColor(colorFrom(s, "color"));
        return w;
    });
    registerType("Column", [](const json& s) { return std::make_unique<Column>(s.value("spacing", 4.f), s.value("padding", 0.f)); });
    registerType("Window", [](const json& s) {
        auto w = std::make_unique<Window>(text(s, "title"), s.value("closable", false));
        w->setDraggable(s.value("draggable", true));
        return w;
    });
}

// ------------------------------------------------------------------ building

void WidgetFactory::applyCommon(Widget& w, const json& spec) {
    if (spec.contains("id")) {
        w.setId(spec.at("id").get<std::string>());
    }
    if (spec.contains("size")) {
        w.setSize(vec(spec, "size"));
    }
    if (spec.contains("position")) {
        w.setPosition(vec(spec, "position"));
    }
    if (spec.contains("anchor")) {
        w.setAnchor(anchorFrom(spec.at("anchor").get<std::string>()), vec(spec, "offset"));
    }
    w.setFillParent(spec.value("fill", false));
    w.setVisible(spec.value("visible", true));
    w.setEnabled(spec.value("enabled", true));
    if (spec.contains("transparent")) {
        w.setMouseTransparent(spec.at("transparent").get<bool>());
    }
}

std::unique_ptr<Widget> WidgetFactory::create(const json& spec) const {
    if (!spec.is_object()) {
        throw LayoutError("a widget spec must be a JSON object");
    }
    const std::string type = spec.value("type", std::string());
    const auto it = creators_.find(type);
    if (it == creators_.end()) {
        throw LayoutError("unknown widget type '" + type + "'");
    }
    std::unique_ptr<Widget> widget = it->second(spec);
    applyCommon(*widget, spec);
    for (const json& child : spec.value("children", json::array())) {
        widget->adopt(create(child));
    }
    return widget;
}

Widget& WidgetFactory::build(Widget& parent, const json& spec) const {
    try {
        if (!spec.is_array()) {
            return parent.adopt(create(spec));
        }
        std::vector<std::unique_ptr<Widget>> built;
        for (const json& s : spec) {
            built.push_back(create(s));
        }
        for (auto& w : built) {
            parent.adopt(std::move(w));
        }
        return parent;
    } catch (const nlohmann::json::exception& e) {
        throw LayoutError(e.what());
    }
}

Widget& WidgetFactory::buildFromFile(Widget& parent, const std::filesystem::path& file) const {
    std::ifstream in(file);
    if (!in) {
        throw LayoutError("cannot open " + file.string());
    }
    const json spec = json::parse(in, nullptr, false);
    if (spec.is_discarded()) {
        throw LayoutError("invalid JSON in " + file.string());
    }
    return build(parent, spec);
}

}  // namespace g2d::gui
