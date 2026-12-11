#pragma once
#include "Gui/Label.h"
#include "ui/LoginForm.h"

#include <functional>
#include <string>

namespace g2d::ui {

// Whole login screen: title, the login form, status message and server address.
class LoginScreen : public gui::Widget
{
public:
	LoginScreen();
	std::function<void()> onLogin;
	void setCredentials(const std::string& login, const std::string& password);
	std::string loginName() const { return m_form->loginBox().text(); }
	std::string password() const { return m_form->password().text(); }
	void setStatus(const std::string& text) { m_status->setText(text); }
	void setServer(const std::string& text) { m_server->setText(text); }
	void setEditable(bool editable) { m_form->setEditable(editable); }
	void focusInput(); // the first empty field

private:
	void addTitle();
	gui::Label& addFooter(float offsetY, unsigned textSize, sf::Color color);

	LoginForm* m_form = nullptr;
	gui::Label* m_status = nullptr;
	gui::Label* m_server = nullptr;
};

} // namespace g2d::ui
