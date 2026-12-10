#pragma once
#include "Gui/Widget.h"

#include <functional>
#include <string>

namespace g2d::gui {

// Check box with a text on its right; `onChange` fires when the user toggles it.
class CheckBox : public Widget
{
public:
	explicit CheckBox(std::string text = {}, bool checked = false);
	std::function<void(bool)> onChange;
	void setChecked(bool checked) { m_checked = checked; } // no callback
	bool isChecked() const { return m_checked; }
	void setText(std::string text) { m_text = std::move(text); }
	void onDraw(const DrawContext& context) const override;
	void onMouseRelease(sf::Vector2f local, sf::Mouse::Button button, bool inside) override;

private:
	std::string m_text;
	bool m_checked;
};

} // namespace g2d::gui
