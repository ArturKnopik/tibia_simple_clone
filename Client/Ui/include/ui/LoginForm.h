#pragma once
#include "Gui/Button.h"
#include "Gui/Label.h"
#include "Gui/TextBox.h"
#include "Gui/Window.h"

#include <functional>

namespace g2d::ui {

// The "Login" window: login and password fields and the login button.
class LoginForm : public gui::Window
{
public:
	static constexpr float WIDTH = 380.f;
	static constexpr float HEIGHT = 226.f;

	LoginForm();
	std::function<void()> onSubmit; // Enter in a field or the button
	gui::TextBox& loginBox() { return *m_loginBox; }
	gui::TextBox& password() { return *m_password; }
	void setEditable(bool editable);

private:
	gui::TextBox& addField(const char* label, float y);
	void addHint();

	gui::TextBox* m_loginBox = nullptr;
	gui::TextBox* m_password = nullptr;
	gui::Button* m_login = nullptr;
};

} // namespace g2d::ui
