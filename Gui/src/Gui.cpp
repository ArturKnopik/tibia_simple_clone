#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

namespace {

// The widget that takes keyboard focus when `w` is clicked: itself or its nearest focusable ancestor.
Widget* focusTarget(Widget* w)
{
	for (; w; w = w->parent()) {
		if (w->isFocusable() && w->isEnabled()) {
			return w;
		}
	}
	return nullptr;
}

void raiseWindows(Widget* w)
{
	for (; w; w = w->parent()) {
		if (w->raisesOnClick()) {
			w->bringToFront();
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
	const auto n = std::ptrdiff_t(list.size());
	const auto it = std::find(list.begin(), list.end(), m_focused);
	std::ptrdiff_t index = 0;
	if (it == list.end()) {
		index = backwards ? n - 1 : 0;
	} else {
		index = ((it - list.begin()) + (backwards ? n - 1 : 1)) % n;
	}
	setFocus(list[size_t(index)]);
}

// ------------------------------------------------------------------ events

bool Gui::handleEvent(const sf::Event& event)
{
	dropInactiveWidgets();
	if (const auto* m = event.getIf<sf::Event::MouseButtonPressed>()) {
		return onMousePressed(*m);
	}
	if (const auto* m = event.getIf<sf::Event::MouseButtonReleased>()) {
		return onMouseReleased(*m);
	}
	if (const auto* m = event.getIf<sf::Event::MouseMoved>()) {
		return onMouseMoved(*m);
	}
	if (const auto* m = event.getIf<sf::Event::MouseWheelScrolled>()) {
		return onMouseWheel(*m);
	}
	if (const auto* k = event.getIf<sf::Event::KeyPressed>()) {
		return onKeyPressed(*k);
	}
	if (const auto* t = event.getIf<sf::Event::TextEntered>()) {
		return onTextEntered(*t);
	}
	if (const auto* r = event.getIf<sf::Event::Resized>()) {
		setViewSize(sf::Vector2f(r->size));
	}
	return false;
}

bool Gui::onMousePressed(const sf::Event::MouseButtonPressed& m)
{
	const sf::Vector2f p = toGui(m.position);
	Widget* hit = m_root.hitTest(p);
	if (!hit) {
		setFocus(nullptr);
		return false;
	}
	m_pressed = hit;
	m_pressedButton = m.button;
	raiseWindows(hit);
	setFocus(focusTarget(hit));
	if (hit->isEnabled()) {
		hit->onMousePress(p - hit->globalPosition(), m.button);
	}
	return true;
}

bool Gui::onMouseReleased(const sf::Event::MouseButtonReleased& m)
{
	if (!m_pressed || m.button != m_pressedButton) {
		return false;
	}
	Widget* w = m_pressed;
	m_pressed = nullptr;
	const sf::Vector2f p = toGui(m.position);
	if (w->isEnabled()) {
		w->onMouseRelease(p - w->globalPosition(), m.button, w->contains(p));
	}
	return true;
}

bool Gui::onMouseMoved(const sf::Event::MouseMoved& m)
{
	const sf::Vector2f p = toGui(m.position);
	m_mouse = p;
	m_hovered = m_root.hitTest(p);
	if (!m_pressed) {
		return false;
	}
	if (m_pressed->isEnabled()) {
		m_pressed->onMouseDrag(p - m_pressed->globalPosition());
	}
	return true;
}

bool Gui::onMouseWheel(const sf::Event::MouseWheelScrolled& m)
{
	Widget* hit = m_root.hitTest(toGui(m.position));
	if (!hit) {
		return false;
	}
	for (Widget* w = hit; w; w = w->parent()) {
		if (w->isEnabled() && w->onMouseWheel(m.delta)) {
			break;
		}
	}
	return true; // the wheel over a widget never reaches the game
}

bool Gui::onKeyPressed(const sf::Event::KeyPressed& k)
{
	if (!m_focused) {
		return false;
	}
	if (k.code == sf::Keyboard::Key::Tab) {
		focusNext(k.shift);
		return true;
	}
	return m_focused->onKey(k);
}

bool Gui::onTextEntered(const sf::Event::TextEntered& t) { return m_focused && m_focused->onText(t.unicode); }

// ------------------------------------------------------------------ frame

void Gui::update(float dt)
{
	m_time += dt;
	dropInactiveWidgets();
	m_root.update(dt);
}

void Gui::draw(sf::RenderTarget& target)
{
	m_root.layout(m_root.size());
	target.setView(sf::View(sf::FloatRect({0.f, 0.f}, m_root.size()))); // scaled up to the whole target
	const DrawContext ctx{target, m_theme, m_time};
	m_root.draw(ctx);
	if (m_dragPreview) {
		m_dragPreview(ctx, m_mouse);
	}
}

} // namespace g2d::gui
