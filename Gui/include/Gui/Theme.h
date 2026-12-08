#pragma once
#include <SFML/Graphics/Color.hpp>
#include <SFML/Graphics/Font.hpp>

namespace g2d::gui {

// Colours and metrics shared by all widgets of one Gui. The font is optional: without it nothing
// textual is drawn, but layout and input still work (headless tests).
struct Theme {
    const sf::Font* font = nullptr;
    unsigned textSize = 14;
    float padding = 6.f;
    float lineSpacing = 3.f;

    sf::Color text{225, 220, 210};
    sf::Color textDisabled{120, 116, 110};
    sf::Color textOutline{0, 0, 0, 200};
    sf::Color accent{232, 198, 110};

    sf::Color panel{44, 41, 38, 235};
    sf::Color light{98, 92, 84};
    sf::Color dark{12, 11, 10};

    sf::Color titleBar{66, 58, 48};
    sf::Color titleText{240, 214, 150};

    sf::Color button{74, 68, 60};
    sf::Color buttonHover{96, 88, 76};
    sf::Color buttonPressed{50, 46, 40};
    sf::Color buttonDisabled{52, 50, 48};

    sf::Color input{18, 18, 22};
    sf::Color placeholder{110, 110, 120};
    sf::Color barBackground{20, 16, 14, 230};
};

}  // namespace g2d::gui
