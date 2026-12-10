// Headless tests of the gui library: event routing, focus, text editing, windows (no window or font needed).
#include "Gui/Gui.h"
#include "Gui/WidgetFactory.h"
#include "Gui/Widgets.h"

#include <gtest/gtest.h>

using namespace g2d::gui;

namespace {

sf::Event press(float x, float y, sf::Mouse::Button button = sf::Mouse::Button::Left)
{
	return sf::Event::MouseButtonPressed{button, {int(x), int(y)}};
}

sf::Event release(float x, float y, sf::Mouse::Button button = sf::Mouse::Button::Left)
{
	return sf::Event::MouseButtonReleased{button, {int(x), int(y)}};
}

sf::Event move(float x, float y) { return sf::Event::MouseMoved{{int(x), int(y)}}; }

sf::Event key(sf::Keyboard::Key code, bool shift = false, bool control = false)
{
	sf::Event::KeyPressed keyPress{};
	keyPress.code = code;
	keyPress.shift = shift;
	keyPress.control = control;
	return keyPress;
}

sf::Event text(char32_t character) { return sf::Event::TextEntered{character}; }

void type(Gui& gui, const std::string& typed)
{
	for (char character : typed) {
		gui.handleEvent(text(char32_t(character)));
	}
}

struct GuiFixture : ::testing::Test
{
	Gui gui;
	void SetUp() override { gui.setViewSize({800.f, 600.f}); }
	void layout() { gui.root().layout(gui.viewSize()); }
};

} // namespace

TEST_F(GuiFixture, ButtonClicksOnlyWhenReleasedInside)
{
	int clicks = 0;
	auto& button = gui.root().add<Button>("OK", [&] { ++clicks; });
	button.setPosition({10.f, 10.f});
	button.setSize({100.f, 30.f});
	EXPECT_TRUE(gui.handleEvent(press(20, 20)));
	EXPECT_TRUE(button.isPressed());
	EXPECT_TRUE(gui.handleEvent(release(25, 25)));
	EXPECT_EQ(clicks, 1);
	gui.handleEvent(press(20, 20));
	gui.handleEvent(release(300, 300)); // dragged away: no click
	EXPECT_EQ(clicks, 1);
	button.setEnabled(false);
	gui.handleEvent(press(20, 20));
	gui.handleEvent(release(20, 20));
	EXPECT_EQ(clicks, 1);
}

TEST_F(GuiFixture, ClicksOutsideWidgetsReachTheGame)
{
	auto& screen = gui.root().add<Widget>();
	screen.setFillParent(true);
	screen.setMouseTransparent(true);
	auto& label = screen.add<Label>("hello");
	label.setPosition({0.f, 0.f});
	label.setSize({200.f, 20.f});
	layout();
	EXPECT_FALSE(gui.handleEvent(press(5, 5))); // labels are transparent
	EXPECT_FALSE(gui.handleEvent(release(5, 5)));
	EXPECT_FALSE(gui.handleEvent(key(sf::Keyboard::Key::E))); // nothing focused
}

TEST_F(GuiFixture, TextBoxEditing)
{
	auto& box = gui.root().add<TextBox>();
	box.setSize({200.f, 24.f});
	box.setMaxLength(8);
	box.focus();
	type(gui, "hello");
	EXPECT_EQ(box.text(), "hello");
	gui.handleEvent(key(sf::Keyboard::Key::Left));
	gui.handleEvent(key(sf::Keyboard::Key::Left));
	gui.handleEvent(key(sf::Keyboard::Key::Backspace));
	EXPECT_EQ(box.text(), "helo");
	EXPECT_EQ(box.caret(), 2u);
	gui.handleEvent(key(sf::Keyboard::Key::Home));
	gui.handleEvent(key(sf::Keyboard::Key::Delete));
	EXPECT_EQ(box.text(), "elo");
	gui.handleEvent(key(sf::Keyboard::Key::End));
	type(gui, "123456789");
	EXPECT_EQ(box.text(), "elo12345"); // max length
	gui.handleEvent(text(U'\r'));      // control characters are ignored
	EXPECT_EQ(box.text(), "elo12345");
	EXPECT_TRUE(gui.handleEvent(key(sf::Keyboard::Key::E))); // swallowed while typing
}

TEST_F(GuiFixture, TextBoxSubmitEscapeAndPassword)
{
	auto& box = gui.root().add<TextBox>();
	box.setPassword(true);
	std::string submitted;
	box.onSubmit = [&](TextBox& textBox) { submitted = textBox.text(); };
	box.focus();
	type(gui, "secret");
	EXPECT_EQ(box.displayText(), "******");
	gui.handleEvent(key(sf::Keyboard::Key::Enter));
	EXPECT_EQ(submitted, "secret");
	EXPECT_FALSE(gui.handleEvent(key(sf::Keyboard::Key::Escape))); // no handler: the app gets Escape
	box.onEscape = [&](TextBox& textBox) { textBox.clear(); };
	EXPECT_TRUE(gui.handleEvent(key(sf::Keyboard::Key::Escape)));
	EXPECT_TRUE(box.text().empty());
}

TEST_F(GuiFixture, TabCyclesFocusAndHiddenWidgetsLoseIt)
{
	auto& firstBox = gui.root().add<TextBox>();
	auto& secondBox = gui.root().add<TextBox>();
	firstBox.focus();
	gui.handleEvent(key(sf::Keyboard::Key::Tab));
	EXPECT_TRUE(secondBox.hasFocus());
	gui.handleEvent(key(sf::Keyboard::Key::Tab));
	EXPECT_TRUE(firstBox.hasFocus());
	gui.handleEvent(key(sf::Keyboard::Key::Tab, true));
	EXPECT_TRUE(secondBox.hasFocus());
	secondBox.setVisible(false);
	gui.update(0.1f);
	EXPECT_EQ(gui.focused(), nullptr);
}

TEST_F(GuiFixture, ClickFocusesTextBoxAndClickOutsideClearsFocus)
{
	auto& box = gui.root().add<TextBox>();
	box.setPosition({100.f, 100.f});
	box.setSize({200.f, 24.f});
	gui.handleEvent(press(150, 110));
	gui.handleEvent(release(150, 110));
	EXPECT_TRUE(box.hasFocus());
	EXPECT_FALSE(gui.handleEvent(press(500, 500)));
	EXPECT_EQ(gui.focused(), nullptr);
}

TEST_F(GuiFixture, AnchorsAndFillParent)
{
	auto& widget = gui.root().add<Widget>();
	widget.setSize({100.f, 50.f});
	widget.setAnchor(Anchor::BottomRight, {-10.f, -10.f});
	auto& child = gui.root().add<Widget>();
	child.setSize({200.f, 100.f});
	child.setAnchor(Anchor::Center);
	auto& focusable = gui.root().add<Widget>();
	focusable.setFillParent(true);
	layout();
	EXPECT_EQ(widget.position(), sf::Vector2f(690.f, 540.f));
	EXPECT_EQ(child.position(), sf::Vector2f(300.f, 250.f));
	EXPECT_EQ(focusable.size(), sf::Vector2f(800.f, 600.f));
}

TEST_F(GuiFixture, WindowDragsByTitleAndComesToFront)
{
	auto& back = gui.root().add<Window>("back");
	back.setPosition({0.f, 0.f});
	back.setSize({300.f, 200.f});
	auto& front = gui.root().add<Window>("front");
	front.setPosition({100.f, 100.f});
	front.setSize({300.f, 200.f});
	gui.handleEvent(press(50, 10)); // title of the back window
	EXPECT_EQ(gui.root().children().back().get(), &back);
	gui.handleEvent(move(150, 60));
	gui.handleEvent(release(150, 60));
	EXPECT_EQ(back.position(), sf::Vector2f(100.f, 50.f));
	gui.handleEvent(press(150, 150)); // body: no drag
	gui.handleEvent(move(400, 400));
	gui.handleEvent(release(400, 400));
	EXPECT_EQ(back.position(), sf::Vector2f(100.f, 50.f));
	gui.handleEvent(press(150, 60));
	gui.handleEvent(move(5000, 5000)); // clamped to the screen
	gui.handleEvent(release(5000, 5000));
	EXPECT_EQ(back.position(), sf::Vector2f(500.f, 580.f));
}

TEST_F(GuiFixture, ClosableWindowHides)
{
	bool closed = false;
	auto& window = gui.root().add<Window>("w", true);
	window.setPosition({0.f, 0.f});
	window.setSize({200.f, 100.f});
	window.onClose = [&] { closed = true; };
	layout();
	gui.handleEvent(press(190, 8));
	gui.handleEvent(release(190, 8));
	EXPECT_TRUE(closed);
	EXPECT_FALSE(window.isVisible());
}

TEST_F(GuiFixture, RemovingFocusedWidgetIsSafe)
{
	auto& panel = gui.root().add<Panel>();
	auto& box = panel.add<TextBox>();
	box.focus();
	gui.root().remove(panel);
	EXPECT_EQ(gui.focused(), nullptr);
	EXPECT_FALSE(gui.handleEvent(text(U'a')));
}

TEST_F(GuiFixture, TextLogKeepsNewestLinesAndScrolls)
{
	auto& log = gui.root().add<TextLog>();
	log.setSize({300.f, 100.f});
	log.setMaxLines(3);
	for (int i = 0; i < 5; ++i) {
		log.addLine("line " + std::to_string(i), sf::Color::White);
	}
	ASSERT_EQ(log.lines().size(), 3u);
	EXPECT_EQ(log.lines().front().text, "line 2");
	layout();
	EXPECT_TRUE(gui.handleEvent(sf::Event::MouseWheelScrolled{sf::Mouse::Wheel::Vertical, 1.f, {10, 10}}));
	EXPECT_EQ(log.scroll(), 2); // clamped to the oldest line
}

// ------------------------------------------------------------------ controls, layout, scale

TEST_F(GuiFixture, CheckBoxTogglesOnClick)
{
	std::vector<bool> changes;
	auto& box = gui.root().add<CheckBox>("Sound", false);
	box.setPosition({10.f, 10.f});
	box.setSize({150.f, 20.f});
	box.onChange = [&](bool on) { changes.push_back(on); };
	gui.handleEvent(press(20, 15));
	gui.handleEvent(release(20, 15));
	gui.handleEvent(press(20, 15));
	gui.handleEvent(release(20, 15));
	EXPECT_EQ(changes, (std::vector<bool>{true, false}));
	box.setChecked(true); // programmatic: no callback
	EXPECT_EQ(changes.size(), 2u);
	EXPECT_TRUE(box.isChecked());
}

TEST_F(GuiFixture, SliderSnapsClampsAndReportsChanges)
{
	std::vector<float> values;
	auto& slider = gui.root().add<Slider>(0.f, 10.f, 1.f, 3.3f);
	EXPECT_FLOAT_EQ(slider.value(), 3.f);
	slider.setPosition({0.f, 0.f});
	slider.setSize({100.f + Slider::VALUE_WIDTH, 20.f});
	slider.onChange = [&](float value) { values.push_back(value); };
	gui.handleEvent(press(0, 10));  // left end
	gui.handleEvent(move(500, 10)); // dragged far right: clamped
	gui.handleEvent(release(500, 10));
	ASSERT_EQ(values.size(), 2u);
	EXPECT_FLOAT_EQ(values[0], 0.f);
	EXPECT_FLOAT_EQ(values[1], 10.f);
	gui.handleEvent(sf::Event::MouseWheelScrolled{sf::Mouse::Wheel::Vertical, -1.f, {10, 10}});
	EXPECT_FLOAT_EQ(slider.value(), 9.f);
}

TEST_F(GuiFixture, ColumnStacksVisibleChildren)
{
	auto& column = gui.root().add<Column>(5.f, 2.f);
	column.setSize({200.f, 0.f});
	auto& first = column.add<Widget>();
	first.setSize({0.f, 20.f});
	auto& hidden = column.add<Widget>();
	hidden.setSize({0.f, 50.f});
	hidden.setVisible(false);
	auto& second = column.add<Widget>();
	second.setSize({0.f, 30.f});
	layout();
	EXPECT_EQ(first.position(), sf::Vector2f(2.f, 2.f));
	EXPECT_EQ(second.position(), sf::Vector2f(2.f, 27.f));
	EXPECT_EQ(second.size().x, 196.f);
	EXPECT_EQ(column.size().y, 2.f + 20.f + 5.f + 30.f + 2.f);
}

TEST_F(GuiFixture, ScaleMapsPixelsToGuiUnits)
{
	gui.setScale(2.f);
	EXPECT_EQ(gui.viewSize(), sf::Vector2f(400.f, 300.f));
	int clicks = 0;
	auto& button = gui.root().add<Button>("OK", [&] { ++clicks; });
	button.setPosition({100.f, 100.f});
	button.setSize({50.f, 20.f});
	gui.handleEvent(press(110, 110)); // 55,55 in GUI units: outside
	gui.handleEvent(release(110, 110));
	gui.handleEvent(press(220, 220)); // 110,110: inside
	gui.handleEvent(release(220, 220));
	EXPECT_EQ(clicks, 1);
}

// ------------------------------------------------------------------ factory and custom widgets

namespace {

// A custom widget: counts right clicks and exposes a property from its JSON spec.
class ClickCounter : public Widget
{
public:
	explicit ClickCounter(int step) : m_stepSize(step) {}
	int count = 0;
	void onMouseRelease(sf::Vector2f, sf::Mouse::Button button, bool inside) override
	{
		if (inside && button == sf::Mouse::Button::Right) {
			count += m_stepSize;
		}
	}

private:
	int m_stepSize;
};

} // namespace

TEST_F(GuiFixture, FactoryBuildsLayoutWithCustomWidget)
{
	WidgetFactory factory;
	factory.registerType("ClickCounter", [](const WidgetFactory::json& specification) {
		return std::make_unique<ClickCounter>(specification.value("step", 1));
	});
	const auto specification = WidgetFactory::json::parse(R"({
        "type": "Window", "id": "win", "title": "Demo", "size": [300, 200], "anchor": "Center",
        "children": [
            {"type": "Button", "id": "ok", "text": "OK", "position": [10, 30], "size": [80, 24]},
            {"type": "ClickCounter", "id": "counter", "step": 5, "position": [100, 30], "size": [50, 50]},
            {"type": "Column", "id": "col", "position": [10, 90], "size": [200, 0], "children": [
                {"type": "CheckBox", "id": "check", "text": "On", "checked": true, "size": [0, 20]},
                {"type": "LabeledSlider", "id": "volume", "text": "Volume", "min": 0, "max": 100, "step": 10, "value": 50}
            ]}
        ]})");
	factory.build(gui.root(), specification);
	layout();
	auto* window = gui.root().findAs<Window>("win");
	ASSERT_NE(window, nullptr);
	EXPECT_EQ(window->title(), "Demo");
	EXPECT_EQ(window->position(), sf::Vector2f(250.f, 200.f));
	int clicks = 0;
	gui.root().findAs<Button>("ok")->onClick = [&] { ++clicks; };
	gui.handleEvent(press(270, 240));
	gui.handleEvent(release(270, 240));
	EXPECT_EQ(clicks, 1);
	gui.handleEvent(press(360, 240, sf::Mouse::Button::Right));
	gui.handleEvent(release(360, 240, sf::Mouse::Button::Right));
	EXPECT_EQ(gui.root().findAs<ClickCounter>("counter")->count, 5);
	EXPECT_TRUE(gui.root().findAs<CheckBox>("check")->isChecked());
	EXPECT_FLOAT_EQ(gui.root().findAs<LabeledSlider>("volume")->slider().value(), 50.f);
	EXPECT_EQ(gui.root().findAs<Button>("check"), nullptr); // wrong type
}

TEST_F(GuiFixture, FactoryRejectsBadSpecsWithoutSideEffects)
{
	WidgetFactory factory;
	using json = WidgetFactory::json;
	EXPECT_THROW(factory.build(gui.root(), json::parse(R"({"type": "Nope"})")), LayoutError);
	EXPECT_THROW(factory.build(gui.root(), json::parse(R"({"type": "Label", "size": [1]})")), LayoutError);
	EXPECT_THROW(factory.build(gui.root(), json::parse(R"({"type": "Label", "anchor": "Middle"})")), LayoutError);
	EXPECT_THROW(factory.build(gui.root(), json::parse(R"([{"type": "Label"}, {"type": "Nope"}])")), LayoutError);
	EXPECT_TRUE(gui.root().children().empty());
	EXPECT_TRUE(factory.hasType("Window"));
	EXPECT_FALSE(factory.hasType("Nope"));
}
