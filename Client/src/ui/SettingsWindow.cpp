#include "ui/SettingsWindow.h"

#include <format>

namespace g2d::ui {

namespace {

constexpr float PAD = 10.f;
constexpr float ROW_HEIGHT = 22.f;
constexpr float BUTTON_WIDTH = 110.f;
const sf::Color HEADER_COLOR(232, 198, 110);

std::string scaleText(float value) { return std::format("x{:.2f}", value); }

std::string intText(float value) { return std::to_string(int(value)); }

std::string percentText(float value) { return std::format("{}%", int(value)); }

std::string zoomText(float value) { return value <= 0.f ? std::string("auto") : std::format("x{:.2f}", value); }

} // namespace

SettingsWindow::SettingsWindow() : gui::Window("Settings", true)
{
	setSize({WIDTH, 300.f});
	setAnchor(gui::Anchor::Center);
	setVisible(false);
	m_column = &add<gui::Column>(4.f);
	m_column->setPosition({PAD, TITLE_HEIGHT + 8.f});
	buildInterfaceSection(*m_column);
	buildGameSection(*m_column);
	buildDebugSection(*m_column);
	buildButtons(*m_column);
}

// ------------------------------------------------------------------ building

void SettingsWindow::addHeader(gui::Widget& parent, const char* text)
{
	auto& label = parent.add<gui::Label>(text);
	label.setSize({0.f, ROW_HEIGHT});
	label.setColor(HEADER_COLOR);
}

template <class T>
void SettingsWindow::addSlider(gui::Widget& parent, const char* label, float min, float max, float step, T& field,
                               std::function<std::string(float)> format, Notify notify)
{
	auto& row = parent.add<gui::LabeledSlider>(label, min, max, step, float(field));
	gui::Slider& slider = row.slider();
	slider.format = std::move(format);
	slider.onChange = [this, &field, notify](float value) {
		field = T(value);
		(this->*notify)();
	};
	m_refreshers.push_back([&slider, &field] { slider.setValue(float(field)); });
}

void SettingsWindow::addCheck(gui::Widget& parent, const char* label, bool& field, Notify notify)
{
	auto& box = parent.add<gui::CheckBox>(label, field);
	box.setSize({0.f, ROW_HEIGHT});
	box.onChange = [this, &field, notify](bool checked) {
		field = checked;
		(this->*notify)();
	};
	m_refreshers.push_back([&box, &field] { box.setChecked(field); });
}

void SettingsWindow::buildInterfaceSection(gui::Widget& parent)
{
	using S = ClientSettings;
	addHeader(parent, "Interface");
	addSlider(parent, "HUD scale", S::MIN_HUD_SCALE, S::MAX_HUD_SCALE, 0.05f, m_settings.hudScale, scaleText,
	          &SettingsWindow::settingsChanged);
	addSlider(parent, "Font size", float(S::MIN_FONT_SIZE), float(S::MAX_FONT_SIZE), 1.f, m_settings.fontSize, intText,
	          &SettingsWindow::settingsChanged);
	addSlider(parent, "Window opacity", float(S::MIN_OPACITY), float(S::MAX_OPACITY), 5.f, m_settings.windowOpacity,
	          percentText, &SettingsWindow::settingsChanged);
	addCheck(parent, "Show FPS", m_settings.showFps, &SettingsWindow::settingsChanged);
	addCheck(parent, "Resizable window", m_settings.resizableWindow, &SettingsWindow::settingsChanged);
	addCheck(parent, "Pin chat", m_settings.chatPinned, &SettingsWindow::settingsChanged);
}

void SettingsWindow::buildGameSection(gui::Widget& parent)
{
	using S = ClientSettings;
	addHeader(parent, "Game");
	addCheck(parent, "Show names", m_settings.showNames, &SettingsWindow::settingsChanged);
	addCheck(parent, "Show health bars", m_settings.showHealthBars, &SettingsWindow::settingsChanged);
	addCheck(parent, "Vertical sync", m_settings.vsync, &SettingsWindow::settingsChanged);
	addSlider(parent, "FPS limit", float(S::MIN_FPS), float(S::MAX_FPS), 10.f, m_settings.fpsLimit, intText,
	          &SettingsWindow::settingsChanged);
}

void SettingsWindow::buildDebugSection(gui::Widget& parent)
{
	m_debugSection = &parent.add<gui::Column>(4.f);
	addHeader(*m_debugSection, "Debug");
	addCheck(*m_debugSection, "Fullscreen (F11)", m_settings.fullscreen, &SettingsWindow::settingsChanged);
	addSlider(*m_debugSection, "Zoom (wheel, +/-)", 0.f, 4.f, 0.25f, m_debug.zoom, zoomText,
	          &SettingsWindow::debugChanged);
	addCheck(*m_debugSection, "Tile stack (F2)", m_debug.stackView, &SettingsWindow::debugChanged);
	addCheck(*m_debugSection, "Collision overlay (F3)", m_debug.collision, &SettingsWindow::debugChanged);
}

void SettingsWindow::buildButtons(gui::Widget& parent)
{
	auto& row = parent.add<gui::Widget>();
	row.setMouseTransparent(true);
	row.setSize({0.f, 34.f});
	auto& defaults = row.add<gui::Button>("Defaults", [this] { resetDefaults(); });
	defaults.setPosition({0.f, 6.f});
	defaults.setSize({BUTTON_WIDTH, 26.f});
	auto& close = row.add<gui::Button>("Close", [this] { this->close(); });
	close.setPosition({WIDTH - 2.f * PAD - BUTTON_WIDTH, 6.f});
	close.setSize({BUTTON_WIDTH, 26.f});
}

// ------------------------------------------------------------------ state

void SettingsWindow::refresh(const ClientSettings& settings, const DebugOptions& debug, bool debugMode)
{
	m_settings = settings;
	m_debug = debug;
	m_debugSection->setVisible(debugMode);
	for (auto& refresh : m_refreshers) {
		refresh();
	}
}

void SettingsWindow::open(const ClientSettings& settings, const DebugOptions& debug, bool debugMode)
{
	refresh(settings, debug, debugMode);
	setVisible(true);
	bringToFront();
}

void SettingsWindow::settingsChanged()
{
	m_settings.clamp();
	if (onSettingsChanged) {
		onSettingsChanged(m_settings);
	}
}

void SettingsWindow::debugChanged()
{
	if (onDebugChanged) {
		onDebugChanged(m_debug);
	}
}

// Interface/game defaults; debug mode itself stays as it is.
void SettingsWindow::resetDefaults()
{
	ClientSettings defaults;
	defaults.debug = m_settings.debug;
	defaults.fullscreen = m_settings.fullscreen;
	m_settings = defaults;
	for (auto& refresh : m_refreshers) {
		refresh();
	}
	settingsChanged();
}

void SettingsWindow::close()
{
	setVisible(false);
	if (onClose) {
		onClose();
	}
}

void SettingsWindow::onLayout(sf::Vector2f parentSize)
{
	m_column->setSize({WIDTH - 2.f * PAD, m_column->preferredHeight()});
	setSize({WIDTH, TITLE_HEIGHT + 8.f + m_column->size().y + PAD});
	gui::Window::onLayout(parentSize);
}

} // namespace g2d::ui
