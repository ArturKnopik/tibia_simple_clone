#include "Gui/Widget.h"

#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

namespace {

sf::Vector2f anchorFactor(Anchor anchor)
{
	const int i = int(anchor);
	return {float(i % 3) * 0.5f, float(i / 3) * 0.5f};
}

sf::Vector2f anchoredPosition(Anchor anchor, sf::Vector2f offset, sf::Vector2f parentSize, sf::Vector2f size)
{
	const sf::Vector2f factor = anchorFactor(anchor);
	return {factor.x * (parentSize.x - size.x) + offset.x, factor.y * (parentSize.y - size.y) + offset.y};
}

} // namespace

Widget::~Widget()
{
	clearChildren();
	if (m_gui) {
		m_gui->forget(this);
	}
}

// ------------------------------------------------------------------ tree

Widget& Widget::adopt(std::unique_ptr<Widget> child)
{
	child->m_parent = this;
	child->setGui(m_gui);
	m_children.push_back(std::move(child));
	return *m_children.back();
}

Widget* Widget::find(std::string_view id)
{
	if (m_id == id) {
		return this;
	}
	for (auto& child : m_children) {
		if (Widget* hit = child->find(id)) {
			return hit;
		}
	}
	return nullptr;
}

void Widget::setGui(Gui* gui)
{
	m_gui = gui;
	for (auto& child : m_children) {
		child->setGui(gui);
	}
}

void Widget::remove(Widget& child)
{
	auto found =
	    std::find_if(m_children.begin(), m_children.end(), [&](const auto& owned) { return owned.get() == &child; });
	if (found != m_children.end()) {
		m_children.erase(found);
	}
}

void Widget::clearChildren()
{
	while (!m_children.empty()) {
		m_children.pop_back();
	}
}

void Widget::bringToFront()
{
	if (!m_parent) {
		return;
	}
	auto& siblings = m_parent->m_children;
	auto found = std::find_if(siblings.begin(), siblings.end(), [&](const auto& child) { return child.get() == this; });
	if (found != siblings.end()) {
		std::rotate(found, found + 1, siblings.end());
	}
}

// ------------------------------------------------------------------ geometry and state

void Widget::setPosition(sf::Vector2f position)
{
	m_position = position;
	m_anchor.reset();
}

void Widget::setAnchor(Anchor anchor, sf::Vector2f offset) { m_anchor = std::make_pair(anchor, offset); }

sf::Vector2f Widget::globalPosition() const { return m_parent ? m_parent->globalPosition() + m_position : m_position; }

bool Widget::contains(sf::Vector2f global) const { return globalBounds().contains(global); }

bool Widget::isVisible() const { return m_visible && (!m_parent || m_parent->isVisible()); }

bool Widget::isEnabled() const { return m_enabled && (!m_parent || m_parent->isEnabled()); }

bool Widget::hasFocus() const { return m_gui && m_gui->focused() == this; }

bool Widget::isHovered() const { return m_gui && m_gui->hovered() == this; }

bool Widget::isPressed() const { return m_gui && m_gui->pressed() == this; }

void Widget::focus()
{
	if (m_gui) {
		m_gui->setFocus(this);
	}
}

// ------------------------------------------------------------------ framework

void Widget::layout(sf::Vector2f parentSize)
{
	if (m_fillParent) {
		m_position = {};
		m_size = parentSize;
	} else if (m_anchor) {
		m_position = anchoredPosition(m_anchor->first, m_anchor->second, parentSize, m_size);
	}
	onLayout(parentSize);
	for (auto& child : m_children) {
		child->layout(m_size);
	}
}

void Widget::update(float deltaSeconds)
{
	if (!m_visible) {
		return;
	}
	onUpdate(deltaSeconds);
	for (auto& child : m_children) {
		child->update(deltaSeconds);
	}
}

void Widget::draw(const DrawContext& context) const
{
	if (!m_visible) {
		return;
	}
	onDraw(context);
	for (auto& child : m_children) {
		child->draw(context);
	}
}

Widget* Widget::hitTest(sf::Vector2f global)
{
	if (!m_visible) {
		return nullptr;
	}
	for (auto reverseChild = m_children.rbegin(); reverseChild != m_children.rend(); ++reverseChild) {
		if (Widget* hit = (*reverseChild)->hitTest(global)) {
			return hit;
		}
	}
	if (!m_mouseTransparent && contains(global)) {
		return this;
	}
	return nullptr;
}

void Widget::collectFocusable(std::vector<Widget*>& out)
{
	if (!m_visible || !m_enabled) {
		return;
	}
	if (isFocusable()) {
		out.push_back(this);
	}
	for (auto& child : m_children) {
		child->collectFocusable(out);
	}
}

} // namespace g2d::gui
