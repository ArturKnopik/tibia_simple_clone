#include "ui/LoginScreen.h"

namespace g2d::ui {

namespace {

const sf::Color TITLE_COLOR(230, 200, 120);
const sf::Color ERROR_COLOR(240, 120, 100);
const sf::Color SERVER_COLOR(120, 120, 120);

} // namespace

LoginScreen::LoginScreen()
{
	setFillParent(true);
	setMouseTransparent(true);
	addTitle();
	m_form = &add<LoginForm>();
	m_form->setAnchor(gui::Anchor::Center, {0.f, 10.f});
	m_form->onSubmit = [this] {
		if (onLogin) {
			onLogin();
		}
	};
	m_status = &addFooter(LoginForm::HEIGHT / 2.f + 40.f, 17, ERROR_COLOR);
	m_server = &add<gui::Label>("", gui::Align::Center);
	m_server->setSize({400.f, 20.f});
	m_server->setAnchor(gui::Anchor::Bottom, {0.f, -24.f});
	m_server->setColor(SERVER_COLOR);
}

void LoginScreen::addTitle()
{
	auto& title = add<gui::Label>("Game2D", gui::Align::Center);
	title.setSize({400.f, 60.f});
	title.setAnchor(gui::Anchor::Top, {0.f, 90.f});
	title.setTextSize(48);
	title.setColor(TITLE_COLOR);
}

gui::Label& LoginScreen::addFooter(float offsetY, unsigned textSize, sf::Color color)
{
	auto& label = add<gui::Label>("", gui::Align::Center);
	label.setSize({700.f, 24.f});
	label.setAnchor(gui::Anchor::Center, {0.f, offsetY});
	label.setTextSize(textSize);
	label.setColor(color);
	return label;
}

void LoginScreen::setCredentials(const std::string& login, const std::string& password)
{
	m_form->loginBox().setText(login);
	m_form->password().setText(password);
}

void LoginScreen::focusInput()
{
	if (m_form->loginBox().text().empty()) {
		m_form->loginBox().focus();
	} else {
		m_form->password().focus();
	}
}

} // namespace g2d::ui
