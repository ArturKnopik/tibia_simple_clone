#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

namespace {

// The widget that takes keyboard focus when `w` is clicked: itself or its nearest focusable ancestor.
Widget* focusTarget(Widget* widget)
{
	for (; widget; widget = widget->parent()) {
		if (widget->isFocusable() && widget->isEnabled()) {
			return widget;
		}
	}
	return nullptr;
}

void raiseWindows(Widget* widget)
{
	for (; widget; widget = widget->parent()) {
		if (widget->raisesOnClick()) {
			widget->bringToFront();
		}
	}
}

} // namespace

Gui::Gui()
{
	m_root.m_gui = this;
	m_root.setMouseTransparent(true);
}

Gui::~Gui() = default;

void Gui::setViewSize(sf::Vector2f pixels)
{
	m_pixelSize = pixels;
	m_root.setSize(pixels / m_scale);
}

void Gui::setScale(float scale)
{
	m_scale = std::clamp(scale, 0.25f, 4.f);
	setViewSize(m_pixelSize);
}

void Gui::forget(const Widget* widget)
{
	if (m_focused == widget) {
		m_focused = nullptr;
	}
	if (m_hovered == widget) {
		m_hovered = nullptr;
	}
	if (m_pressed == widget) {
		m_pressed = nullptr;
	}
}

// Hidden or disabled widgets must not keep the keyboard or a mouse capture.
void Gui::dropInactiveWidgets()
{
	if (m_focused && (!m_focused->isVisible() || !m_focused->isEnabled())) {
		setFocus(nullptr);
	}
	if (m_pressed && !m_pressed->isVisible()) {
		m_pressed = nullptr;
	}
	if (m_hovered && !m_hovered->isVisible()) {
		m_hovered = nullptr;
	}
}

// ------------------------------------------------------------------ focus

void Gui::setFocus(Widget* widget)
{
	if (widget == m_focused) {
		return;
	}
	Widget* old = m_focused;
	m_focused = widget;
	if (old) {
		old->onFocusChanged(false);
	}
	if (widget) {
		widget->onFocusChanged(true);
	}
}

void Gui::focusNext(bool backwards)
{
	std::vector<Widget*> list;
	m_root.collectFocusable(list);
	if (list.empty()) {
		return;
	}
	const auto count = std::ptrdiff_t(list.size());
	const auto focused = std::find(list.begin(), list.end(), m_focused);
	std::ptrdiff_t index = 0;
	if (focused == list.end()) {
		index = backwards ? count - 1 : 0;
	} else {
		index = ((focused - list.begin()) + (backwards ? count - 1 : 1)) % count;
	}
	setFocus(list[size_t(index)]);
}

// ------------------------------------------------------------------ events

bool Gui::handleEvent(const sf::Event& event)
{
	dropInactiveWidgets();
	if (const auto* mousePress = event.getIf<sf::Event::MouseButtonPressed>()) {
		return onMousePressed(*mousePress);
	}
	if (const auto* mouseRelease = event.getIf<sf::Event::MouseButtonReleased>()) {
		return onMouseReleased(*mouseRelease);
	}
	if (const auto* mouseMove = event.getIf<sf::Event::MouseMoved>()) {
		return onMouseMoved(*mouseMove);
	}
	if (const auto* wheel = event.getIf<sf::Event::MouseWheelScrolled>()) {
		return onMouseWheel(*wheel);
	}
	if (const auto* keyPress = event.getIf<sf::Event::KeyPressed>()) {
		return onKeyPressed(*keyPress);
	}
	if (const auto* textEvent = event.getIf<sf::Event::TextEntered>()) {
		return onTextEntered(*textEvent);
	}
	if (const auto* resize = event.getIf<sf::Event::Resized>()) {
		setViewSize(sf::Vector2f(resize->size));
	}
	return false;
}

bool Gui::onMousePressed(const sf::Event::MouseButtonPressed& mousePress)
{
	const sf::Vector2f point = toGui(mousePress.position);
	Widget* hit = m_root.hitTest(point);
	if (!hit) {
		setFocus(nullptr);
		return false;
	}
	m_pressed = hit;
	m_pressedButton = mousePress.button;
	raiseWindows(hit);
	setFocus(focusTarget(hit));
	if (hit->isEnabled()) {
		hit->onMousePress(point - hit->globalPosition(), mousePress.button);
	}
	return true;
}

bool Gui::onMouseReleased(const sf::Event::MouseButtonReleased& mouseRelease)
{
	if (!m_pressed || mouseRelease.button != m_pressedButton) {
		return false;
	}
	Widget* widget = m_pressed;
	m_pressed = nullptr;
	const sf::Vector2f point = toGui(mouseRelease.position);
	if (widget->isEnabled()) {
		widget->onMouseRelease(point - widget->globalPosition(), mouseRelease.button, widget->contains(point));
	}
	return true;
}

bool Gui::onMouseMoved(const sf::Event::MouseMoved& mouseMove)
{
	const sf::Vector2f point = toGui(mouseMove.position);
	m_mouse = point;
	m_hovered = m_root.hitTest(point);
	if (!m_pressed) {
		return false;
	}
	if (m_pressed->isEnabled()) {
		m_pressed->onMouseDrag(point - m_pressed->globalPosition());
	}
	return true;
}

bool Gui::onMouseWheel(const sf::Event::MouseWheelScrolled& wheel)
{
	Widget* hit = m_root.hitTest(toGui(wheel.position));
	if (!hit) {
		return false;
	}
	for (Widget* widget = hit; widget; widget = widget->parent()) {
		if (widget->isEnabled() && widget->onMouseWheel(wheel.delta)) {
			break;
		}
	}
	return true; // the wheel over a widget never reaches the game
}

bool Gui::onKeyPressed(const sf::Event::KeyPressed& keyPress)
{
	if (!m_focused) {
		return false;
	}
	if (keyPress.code == sf::Keyboard::Key::Tab) {
		focusNext(keyPress.shift);
		return true;
	}
	return m_focused->onKey(keyPress);
}

bool Gui::onTextEntered(const sf::Event::TextEntered& textEvent)
{
	return m_focused && m_focused->onText(textEvent.unicode);
}

// ------------------------------------------------------------------ frame

void Gui::update(float deltaSeconds)
{
	m_time += deltaSeconds;
	dropInactiveWidgets();
	m_root.update(deltaSeconds);
}

void Gui::draw(sf::RenderTarget& target)
{
	m_root.layout(m_root.size());
	target.setView(sf::View(sf::FloatRect({0.f, 0.f}, m_root.size()))); // scaled up to the whole target
	const DrawContext context{target, m_theme, m_time};
	m_root.draw(context);
	if (m_dragPreview) {
		m_dragPreview(context, m_mouse);
	}
}

} // namespace g2d::gui
