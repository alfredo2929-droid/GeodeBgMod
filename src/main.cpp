#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {

struct Param {
    char const* key;
    char const* label;
    double min;
    double max;
    double def;
};

constexpr Param PARAMS[] = {
    {"zoom", "Zoom", 0.5, 3.0, 1.0},
    {"pos-x", "Posizione X", -300.0, 300.0, 0.0},
    {"pos-y", "Posizione Y", -200.0, 200.0, 0.0},
    {"opacity", "Opacita sfondo", 0.0, 1.0, 1.0},
    {"button-opacity", "Trasparenza Bottoni", 80.0, 220.0, 150.0},
};

double value(std::size_t index) {
    auto const& param = PARAMS[index];
    return std::clamp(
        Mod::get()->getSavedValue<double>(param.key, param.def),
        param.min,
        param.max
    );
}

auto imagePath() {
    return Mod::get()->getSaveDir() / "background.img";
}

CCGLProgram* glassProgram() {
    static CCGLProgram* program = nullptr;
    static bool attempted = false;
    if (attempted) return program;
    attempted = true;

    auto resources = Mod::get()->getResourcesDir();
    auto vertex = file::readString(resources / "glass.vsh");
    auto fragment = file::readString(resources / "glass.fsh");
    if (!vertex || !fragment) {
        log::error("Impossibile leggere gli shader glass");
        return nullptr;
    }

    program = new CCGLProgram();
    if (!program->initWithVertexShaderByteArray(
            vertex.unwrap().c_str(), fragment.unwrap().c_str())) {
        log::error("Impossibile inizializzare lo shader glass");
        program->release();
        program = nullptr;
        return nullptr;
    }
    program->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
    program->addAttribute(kCCAttributeNameColor, kCCVertexAttrib_Color);
    program->addAttribute(kCCAttributeNameTexCoord, kCCVertexAttrib_TexCoords);
    if (!program->link()) {
        log::error("Impossibile collegare lo shader glass");
        program->release();
        program = nullptr;
        return nullptr;
    }
    program->updateUniforms();
    return program;
}

CCSprite* spriteFromImage(std::vector<std::uint8_t>& bytes) {
    if (bytes.size() < 8) return nullptr;

    auto format = bytes[0] == 0xFF && bytes[1] == 0xD8
        ? CCImage::kFmtJpg
        : CCImage::kFmtPng;
    auto image = new CCImage();
    if (!image->initWithImageData(bytes.data(), bytes.size(), format)) {
        image->release();
        return nullptr;
    }

    auto texture = new CCTexture2D();
    if (!texture->initWithImage(image)) {
        texture->release();
        image->release();
        return nullptr;
    }
    image->release();

    texture->setAntiAliasTexParameters();
    auto sprite = CCSprite::createWithTexture(texture);
    texture->release();
    return sprite;
}

CCSprite* loadBackgroundSprite() {
    auto data = file::readBinary(imagePath());
    if (!data) return nullptr;
    auto bytes = data.unwrap();
    return spriteFromImage(bytes);
}

void transformBackground(CCSprite* sprite) {
    if (!sprite) return;
    auto winSize = CCDirector::get()->getWinSize();
    auto contentSize = sprite->getContentSize();
    if (contentSize.width <= 0.f || contentSize.height <= 0.f) return;

    float cover = std::max(
        winSize.width / contentSize.width,
        winSize.height / contentSize.height
    );
    sprite->setScale(cover * static_cast<float>(value(0)));
    sprite->setPosition({
        winSize.width / 2.f + static_cast<float>(value(1)),
        winSize.height / 2.f + static_cast<float>(value(2))
    });
    sprite->setOpacity(static_cast<GLubyte>(std::lround(value(3) * 255.0)));
}

bool installBackground(MenuLayer* layer, CCSprite* sprite) {
    if (!layer || !sprite) return false;

    if (auto old = layer->getChildByID("background"_spr)) {
        old->removeFromParent();
    }
    sprite->setID("background"_spr);
    transformBackground(sprite);
    layer->addChild(sprite, -1);

    if (auto original = layer->getChildByID("main-menu-bg")) {
        original->setVisible(false);
    }
    return true;
}

void updateBackground(MenuLayer* layer) {
    if (!layer) return;
    auto sprite = typeinfo_cast<CCSprite*>(layer->getChildByID("background"_spr));
    transformBackground(sprite);
}

void styleImageTree(CCNode* node, CCGLProgram* program, GLubyte opacity) {
    if (!node) return;
    if (auto sprite = typeinfo_cast<CCSprite*>(node)) {
        sprite->setOpacity(opacity);
        if (program) sprite->setShaderProgram(program);
    }
    if (!node->getChildren()) return;
    for (auto child : CCArrayExt<CCNode*>(node->getChildren())) {
        styleImageTree(child, program, opacity);
    }
}

void applyButtonStyle(MenuLayer* layer) {
    if (!layer) return;
    auto program = glassProgram();
    auto opacity = static_cast<GLubyte>(std::lround(value(4)));

    for (auto menuID : {"main-menu", "bottom-menu", "social-media-menu",
                        "profile-menu", "right-side-menu"}) {
        auto menu = layer->getChildByID(menuID);
        if (!menu || !menu->getChildren()) continue;
        for (auto child : CCArrayExt<CCNode*>(menu->getChildren())) {
            auto item = typeinfo_cast<CCMenuItemSprite*>(child);
            if (!item) continue;

            styleImageTree(item->getNormalImage(), program, opacity);
            styleImageTree(item->getSelectedImage(), program, opacity);
            styleImageTree(item->getDisabledImage(), program, opacity);
        }
    }
}

MenuLayer* findMenu() {
    auto scene = CCDirector::get()->getRunningScene();
    return scene ? scene->getChildByType<MenuLayer>(0) : nullptr;
}

void notifyError(char const* text) {
    Notification::create(text, NotificationIcon::Error)->show();
}

void pickImage() {
    file::FilePickOptions options;
    options.filters = {{"Immagini", {"*.png", "*.jpg", "*.jpeg"}}};

    async::spawn(
        file::pick(file::PickMode::OpenFile, options),
        [](Result<std::optional<asp::fs::Path>> result) {
            if (!result) {
                notifyError("Errore del selettore file");
                return;
            }
            auto picked = result.unwrap();
            if (!picked) return;

            auto data = file::readBinary(*picked);
            if (!data) {
                notifyError("Impossibile leggere l'immagine");
                return;
            }
            auto bytes = data.unwrap();
            bool png = bytes.size() >= 8
                && bytes[0] == 0x89 && bytes[1] == 'P'
                && bytes[2] == 'N' && bytes[3] == 'G';
            bool jpg = bytes.size() >= 3
                && bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF;
            if (!png && !jpg) {
                notifyError("Usa un file PNG o JPG valido");
                return;
            }

            auto sprite = spriteFromImage(bytes);
            if (!sprite) {
                notifyError("Impossibile caricare l'immagine alla risoluzione originale");
                return;
            }
            if (!file::writeBinary(imagePath(), bytes)) {
                notifyError("Impossibile salvare l'immagine");
                return;
            }

            if (auto menu = findMenu()) {
                installBackground(menu, sprite);
            }
        }
    );
}

class GlassPopup : public geode::Popup {
protected:
    Slider* m_sliders[5] = {};
    CCLabelBMFont* m_values[5] = {};

    bool init() {
        if (!Popup::init(420.f, 330.f)) return false;
        this->setTitle("Liquid Glass");

        for (int i = 0; i < 5; i++) {
            float y = 255.f - i * 36.f;
            auto label = CCLabelBMFont::create(PARAMS[i].label, "bigFont.fnt");
            label->setScale(0.35f);
            label->setAnchorPoint({0.f, 0.5f});
            label->setPosition({42.f, y});
            m_mainLayer->addChild(label);

            auto slider = Slider::create(this, menu_selector(GlassPopup::onSlider), 0.7f);
            slider->setPosition({235.f, y});
            slider->getThumb()->setTag(i);
            m_mainLayer->addChild(slider);
            m_sliders[i] = slider;

            m_values[i] = CCLabelBMFont::create("", "bigFont.fnt");
            m_values[i]->setScale(0.35f);
            m_values[i]->setPosition({375.f, y});
            m_mainLayer->addChild(m_values[i]);
        }
        this->refresh();

        auto sprite = ButtonSprite::create("Scegli Immagine");
        sprite->setScale(0.65f);
        auto button = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(GlassPopup::onPick)
        );
        button->setPosition({210.f, 37.f});
        m_buttonMenu->addChild(button);
        return true;
    }

    void refresh() {
        for (int i = 0; i < 5; i++) {
            auto const& param = PARAMS[i];
            double current = value(i);
            m_sliders[i]->setValue(static_cast<float>(
                (current - param.min) / (param.max - param.min)
            ));
            m_sliders[i]->updateBar();
            if (i == 4) {
                m_values[i]->setString(fmt::format("{:.0f}", current).c_str());
            }
            else {
                m_values[i]->setString(fmt::format("{:.2f}", current).c_str());
            }
        }
    }

    void onSlider(CCObject* sender) {
        auto thumb = static_cast<SliderThumb*>(sender);
        int index = thumb->getTag();
        if (index < 0 || index >= 5) return;

        auto const& param = PARAMS[index];
        double current = param.min + (param.max - param.min) * thumb->getValue();
        Mod::get()->setSavedValue<double>(param.key, current);
        if (index == 4) {
            m_values[index]->setString(fmt::format("{:.0f}", current).c_str());
        }
        else {
            m_values[index]->setString(fmt::format("{:.2f}", current).c_str());
        }

        auto menu = findMenu();
        updateBackground(menu);
        applyButtonStyle(menu);
    }

    void onPick(CCObject*) {
        pickImage();
    }

public:
    static GlassPopup* create() {
        auto ret = new GlassPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

class $modify(GlassMenuLayer, MenuLayer) {
    static void onModify(auto& self) {
        (void) self.setHookPriorityAfterPost("MenuLayer::init", "geode.node-ids");
    }

    bool init() {
        if (!MenuLayer::init()) return false;

        auto winSize = CCDirector::get()->getWinSize();
        if (auto sprite = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png")) {
            sprite->setScale(0.5f);
            auto button = CCMenuItemSpriteExtra::create(
                sprite, this, menu_selector(GlassMenuLayer::onGlass)
            );
            auto menu = CCMenu::create();
            menu->setID("glass-menu"_spr);
            menu->setPosition({winSize.width - 25.f, winSize.height - 25.f});
            menu->addChild(button);
            this->addChild(menu, 10);
        }

        installBackground(this, loadBackgroundSprite());
        applyButtonStyle(this);
        this->scheduleOnce(schedule_selector(GlassMenuLayer::lateSetup), 0.2f);
        return true;
    }

    void lateSetup(float) {
        applyButtonStyle(this);
    }

    void onGlass(CCObject*) {
        if (auto popup = GlassPopup::create()) popup->show();
    }
};
