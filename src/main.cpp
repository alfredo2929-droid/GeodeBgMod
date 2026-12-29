#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/async.hpp>
#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>

using namespace geode::prelude;

namespace {

struct Param {
    char const* key;
    char const* label;
    double min, max, def;
};

constexpr Param PARAMS[] = {
    {"zoom",    "Zoom",             0.5,  3.0,  1.0},
    {"pos-x",   "Posizione X",   -300.0, 300.0, 0.0},
    {"pos-y",   "Posizione Y",   -200.0, 200.0, 0.0},
    {"opacity", "Opacita",          0.0,  1.0,  1.0},
    {"blur",    "Intensita Blur",   0.0,  1.0,  0.6},
    {"glass",   "Trasparenza",      0.0,  1.0,  0.75},
    {"rim",     "Luce Bordo",       0.0,  1.5,  0.7},
};

double value(int i) {
    auto const& p = PARAMS[i];
    return std::clamp(Mod::get()->getSavedValue<double>(p.key, p.def), p.min, p.max);
}

auto imagePath() {
    return Mod::get()->getSaveDir() / "background.img";
}

CCGLProgram* makeProgram(char const* name) {
    auto dir = Mod::get()->getResourcesDir();
    auto vsh = file::readString(dir / fmt::format("{}.vsh", name));
    auto fsh = file::readString(dir / fmt::format("{}.fsh", name));
    if (!vsh || !fsh) {
        log::error("Shader {} non trovato", name);
        return nullptr;
    }
    auto vs = vsh.unwrap();
    auto fs = fsh.unwrap();
    auto program = new CCGLProgram();
    if (!program->initWithVertexShaderByteArray(vs.c_str(), fs.c_str())) {
        program->release();
        return nullptr;
    }
    program->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
    program->addAttribute(kCCAttributeNameColor, kCCVertexAttrib_Color);
    program->addAttribute(kCCAttributeNameTexCoord, kCCVertexAttrib_TexCoords);
    if (!program->link()) {
        program->release();
        return nullptr;
    }
    program->updateUniforms();
    return program; // retain count 1
}

void set1f(CCGLProgram* p, char const* n, float v) {
    p->setUniformLocationWith1f(p->getUniformLocationForName(n), v);
}
void set2f(CCGLProgram* p, char const* n, float x, float y) {
    p->setUniformLocationWith2f(p->getUniformLocationForName(n), x, y);
}

// un programma per ogni frame: gli uniform del frame restano memorizzati
std::unordered_map<std::string, CCGLProgram*> s_programs;
CCPoint s_uvMax = {1.f, 1.f};

void updateParams(CCGLProgram* p) {
    p->use();
    set2f(p, "u_uvMax", s_uvMax.x, s_uvMax.y);
    set1f(p, "u_glass", static_cast<float>(value(5)));
    set1f(p, "u_rim", static_cast<float>(value(6)));
}

void updateAllParams() {
    for (auto& [key, program] : s_programs) updateParams(program);
}

void glassSprite(CCSprite* sprite, bool plate) {
    auto tex = sprite->getTexture();
    if (!tex) return;
    auto rect = sprite->getTextureRect();
    if (rect.size.width <= 0 || rect.size.height <= 0) return;

    auto off = sprite->getOffsetPosition();
    bool rot = sprite->isTextureRectRotated();
    bool fx = sprite->isFlipX();
    bool fy = sprite->isFlipY();
    auto key = fmt::format("{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}",
        tex->getName(), rect.origin.x, rect.origin.y, rect.size.width, rect.size.height,
        off.x, off.y, rot, fx, fy, plate);

    CCGLProgram* program = nullptr;
    if (auto it = s_programs.find(key); it != s_programs.end()) {
        program = it->second;
    }
    else {
        program = makeProgram("glass");
        if (!program) return;
        s_programs[key] = program;

        // texel per punto
        float csf = tex->getContentSizeInPixels().width / tex->getContentSize().width;
        float u = csf / tex->getPixelsWide();
        float v = csf / tex->getPixelsHigh();
        float sx = fx ? -1.f : 1.f;
        float sy = fy ? -1.f : 1.f;

        program->use();
        set2f(program, "u_offset", off.x, off.y);
        set2f(program, "u_size", rect.size.width, rect.size.height);
        if (rot) {
            set2f(program, "u_dx", 0.f, v * sx);
            set2f(program, "u_dy", u * sy, 0.f);
        }
        else {
            set2f(program, "u_dx", u * sx, 0.f);
            set2f(program, "u_dy", 0.f, -v * sy);
        }
        set1f(program, "u_premult", tex->hasPremultipliedAlpha() ? 1.f : 0.f);
        set1f(program, "u_plate", plate ? 1.f : 0.f);
        program->setUniformLocationWith1i(program->getUniformLocationForName("u_blur"), 1);
    }
    updateParams(program);
    sprite->setShaderProgram(program);
}

// applica al primo sprite di ogni ramo: le icone figlie restano normali
void glassFace(CCNode* node) {
    if (!node || typeinfo_cast<CCSpriteBatchNode*>(node)) return;
    if (auto sprite = typeinfo_cast<CCSprite*>(node)) {
        glassSprite(sprite, false);
        return;
    }
    if (!node->getChildren()) return;
    for (auto child : CCArrayExt<CCNode*>(node->getChildren())) glassFace(child);
}

// lastra di vetro dietro a icona profilo e forziere
void addPlate(CCNode* item) {
    auto id = "glass-plate"_spr;
    if (item->getChildByID(id)) return;
    auto plate = CCSprite::create("GJ_button_01.png");
    if (!plate) return;
    auto size = item->getContentSize();
    auto ps = plate->getContentSize();
    if (ps.width <= 0 || ps.height <= 0) return;
    plate->setID(id);
    plate->setScaleX((size.width + 6.f) / ps.width);
    plate->setScaleY((size.height + 6.f) / ps.height);
    plate->setPosition({size.width / 2, size.height / 2});
    item->addChild(plate, -1);
    glassSprite(plate, true);
}

void applyGlass(CCNode* layer) {
    for (auto menuID : {"main-menu", "bottom-menu", "social-media-menu",
                        "profile-menu", "right-side-menu"}) {
        auto menu = layer->getChildByID(menuID);
        if (!menu || !menu->getChildren()) continue;
        for (auto child : CCArrayExt<CCNode*>(menu->getChildren())) {
            auto item = typeinfo_cast<CCMenuItemSprite*>(child);
            if (!item) continue;
            bool plate = std::string_view(menuID) == "profile-menu"
                || item->getID() == "daily-chest-button";
            if (plate) addPlate(item);
            else glassFace(item->getNormalImage());
        }
    }
}

// Sfondo + texture sfocata pre-calcolata
class GlassBg : public CCNode {
protected:
    Ref<CCSprite> m_image;
    Ref<CCRenderTexture> m_a;
    Ref<CCRenderTexture> m_b;
    CCGLProgram* m_blur = nullptr;
    bool m_dirty = false;

    ~GlassBg() override {
        CC_SAFE_RELEASE(m_blur);
    }

    bool init() override {
        if (!CCNode::init()) return false;

        auto data = file::readBinary(imagePath());
        if (!data) return false;
        auto bytes = data.unwrap();
        if (bytes.size() < 8) return false;

        auto format = bytes[0] == 0xFF ? CCImage::kFmtJpg : CCImage::kFmtPng;
        auto image = new CCImage();
        CCTexture2D* texture = nullptr;
        int maxSize = CCConfiguration::sharedConfiguration()->getMaxTextureSize();
        if (image->initWithImageData(bytes.data(), bytes.size(), format)
            && image->getWidth() <= maxSize && image->getHeight() <= maxSize) {
            texture = new CCTexture2D();
            if (!texture->initWithImage(image)) CC_SAFE_RELEASE_NULL(texture);
        }
        image->release();
        if (!texture) return false;
        m_image = CCSprite::createWithTexture(texture);
        texture->release();
        if (!m_image) return false;

        auto win = CCDirector::get()->getWinSize();
        auto black = CCLayerColor::create({0, 0, 0, 255});
        this->addChild(black);
        this->addChild(m_image);

        // circa 180 pixel di altezza, a prescindere dalla qualita grafica
        float csf = CCDirector::get()->getContentScaleFactor();
        int h = std::max(1, static_cast<int>(180.f / csf));
        int w = std::max(1, static_cast<int>(h * win.width / win.height));
        m_a = CCRenderTexture::create(w, h);
        m_b = CCRenderTexture::create(w, h);
        m_blur = makeProgram("blur");
        if (!m_a || !m_b || !m_blur) return false;

        this->transform();
        this->rebuild();
        this->scheduleUpdate();
        return true;
    }

    void transform() {
        auto win = CCDirector::get()->getWinSize();
        auto size = m_image->getContentSize();
        float cover = std::max(win.width / size.width, win.height / size.height);
        m_image->setScale(cover * static_cast<float>(value(0)));
        m_image->setPosition({
            win.width / 2 + static_cast<float>(value(1)),
            win.height / 2 + static_cast<float>(value(2))
        });
        m_image->setOpacity(static_cast<GLubyte>(value(3) * 255));
    }

    void blurPass(CCRenderTexture* from, CCRenderTexture* to, float dx, float dy) {
        auto tex = from->getSprite()->getTexture();
        auto sprite = CCSprite::createWithTexture(tex);
        if (!sprite) return;
        sprite->setAnchorPoint({0, 0});
        sprite->setFlipY(true);
        sprite->setBlendFunc({GL_ONE, GL_ZERO});
        sprite->setShaderProgram(m_blur);
        m_blur->use();
        set2f(m_blur, "u_step", dx / tex->getPixelsWide(), dy / tex->getPixelsHigh());
        to->beginWithClear(0, 0, 0, 1);
        sprite->visit();
        to->end();
    }

    void rebuild() {
        auto win = CCDirector::get()->getWinSize();
        auto tex = m_a->getSprite()->getTexture();
        auto small = tex->getContentSize();

        // disegna lo sfondo (stesso zoom e posizione) in piccolo
        auto copy = CCSprite::createWithTexture(m_image->getTexture());
        if (!copy) return;
        float sx = small.width / win.width;
        float sy = small.height / win.height;
        copy->setScaleX(m_image->getScale() * sx);
        copy->setScaleY(m_image->getScale() * sy);
        copy->setPosition({m_image->getPositionX() * sx, m_image->getPositionY() * sy});
        copy->setOpacity(m_image->getOpacity());
        m_a->beginWithClear(0, 0, 0, 1);
        copy->visit();
        m_a->end();

        float radius = static_cast<float>(value(4)) * 2.5f;
        for (int i = 0; i < 3; i++) {
            this->blurPass(m_a, m_b, radius, 0.f);
            this->blurPass(m_b, m_a, 0.f, radius);
        }
        auto pixelSize = tex->getContentSizeInPixels();
        s_uvMax.x = pixelSize.width / tex->getPixelsWide();
        s_uvMax.y = pixelSize.height / tex->getPixelsHigh();
        updateAllParams();
    }

    void update(float) override {
        if (!m_dirty) return;
        m_dirty = false;
        this->transform();
        this->rebuild();
    }

    // lega la texture sfocata all'unita 1 prima che vengano disegnati i pulsanti
    void draw() override {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, m_a->getSprite()->getTexture()->getName());
        glActiveTexture(GL_TEXTURE0);
    }

public:
    static GlassBg* create() {
        auto ret = new GlassBg();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
    void markDirty() { m_dirty = true; }
};

MenuLayer* findMenu() {
    auto scene = CCDirector::get()->getRunningScene();
    return scene ? scene->getChildByType<MenuLayer>(0) : nullptr;
}

bool setupGlass(MenuLayer* layer) {
    if (!layer) return false;
    auto bg = GlassBg::create();
    if (!bg) return false; // immagine assente o non valida: non cambia nulla

    auto id = "background"_spr;
    if (auto old = layer->getChildByID(id)) old->removeFromParent();
    bg->setID(id);

    if (auto original = layer->getChildByID("main-menu-bg")) {
        original->setVisible(false);
        layer->addChild(bg, original->getZOrder());
        bg->setOrderOfArrival(original->getOrderOfArrival());
    }
    else {
        layer->addChild(bg, -10);
    }
    applyGlass(layer);
    return true;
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
            if (!result) return notifyError("Errore del selettore file");
            auto picked = result.unwrap();
            if (!picked) return; // annullato

            auto data = file::readBinary(*picked);
            if (!data) return notifyError("Impossibile leggere l'immagine");
            auto bytes = data.unwrap();

            bool png = bytes.size() > 8 && bytes[0] == 0x89 && bytes[1] == 'P';
            bool jpg = bytes.size() > 8 && bytes[0] == 0xFF && bytes[1] == 0xD8;
            if (!png && !jpg) return notifyError("Usa un file PNG o JPG");

            if (!file::writeBinary(imagePath(), bytes)) {
                return notifyError("Impossibile salvare l'immagine");
            }
            auto menu = findMenu();
            if (!menu) return;
            if (!setupGlass(menu)) {
                notifyError("Immagine troppo grande o non valida");
            }
        }
    );
}

class GlassPopup : public geode::Popup {
protected:
    Slider* m_sliders[7] = {};
    CCLabelBMFont* m_values[7] = {};

    bool init() {
        if (!Popup::init(420.f, 290.f)) return false;
        this->setTitle("Liquid Glass");

        for (int i = 0; i < 7; i++) {
            float y = 245.f - i * 27.f;

            auto label = CCLabelBMFont::create(PARAMS[i].label, "bigFont.fnt");
            label->setScale(0.35f);
            label->setPosition({70.f, y});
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

        this->addButton("Scegli Immagine", menu_selector(GlassPopup::onPick), 115.f);
        this->addButton("Adatta (Reset)", menu_selector(GlassPopup::onReset), 305.f);
        return true;
    }

    void addButton(char const* text, SEL_MenuHandler handler, float x) {
        auto sprite = ButtonSprite::create(text);
        sprite->setScale(0.65f);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, handler);
        button->setPosition({x, 35.f});
        m_buttonMenu->addChild(button);
    }

    void refresh() {
        for (int i = 0; i < 7; i++) {
            auto const& p = PARAMS[i];
            m_sliders[i]->setValue(static_cast<float>((value(i) - p.min) / (p.max - p.min)));
            m_sliders[i]->updateBar();
            m_values[i]->setString(fmt::format("{:.2f}", value(i)).c_str());
        }
    }

    void changed() {
        updateAllParams();
        auto menu = findMenu();
        if (!menu) return;
        if (auto bg = static_cast<GlassBg*>(menu->getChildByID("background"_spr))) {
            bg->markDirty();
        }
    }

    void onSlider(CCObject* sender) {
        auto thumb = static_cast<SliderThumb*>(sender);
        int i = thumb->getTag();
        if (i < 0 || i >= 7) return;
        auto const& p = PARAMS[i];
        double v = p.min + (p.max - p.min) * thumb->getValue();
        Mod::get()->setSavedValue<double>(p.key, v);
        m_values[i]->setString(fmt::format("{:.2f}", v).c_str());
        this->changed();
    }

    void onPick(CCObject*) {
        pickImage();
    }

    void onReset(CCObject*) {
        for (int i = 0; i < 4; i++) {
            Mod::get()->setSavedValue<double>(PARAMS[i].key, PARAMS[i].def);
        }
        this->refresh();
        this->changed();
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
        // dopo node-ids, cosi gli ID esistono gia
        (void) self.setHookPriorityAfterPost("MenuLayer::init", "geode.node-ids");
    }

    bool init() {
        if (!MenuLayer::init()) return false;

        auto win = CCDirector::get()->getWinSize();
        if (auto sprite = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png")) {
            sprite->setScale(0.5f);
            auto button = CCMenuItemSpriteExtra::create(
                sprite, this, menu_selector(GlassMenuLayer::onGlass));
            auto menu = CCMenu::create();
            menu->setID("glass-menu"_spr);
            menu->setPosition({win.width - 25.f, win.height - 25.f});
            menu->addChild(button);
            this->addChild(menu, 10);
        }

        setupGlass(this);
        // secondo passaggio per pulsanti aggiunti in ritardo
        this->scheduleOnce(schedule_selector(GlassMenuLayer::lateGlass), 0.2f);
        return true;
    }

    void lateGlass(float) {
        if (this->getChildByID("background"_spr)) applyGlass(this);
    }

    void onGlass(CCObject*) {
        if (auto popup = GlassPopup::create()) popup->show();
    }
};
