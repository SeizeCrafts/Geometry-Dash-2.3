#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/CCTextInputNode.hpp>
#include <Geode/modify/Slider.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/GeodeUI.hpp>

using namespace geode::prelude;

// Saved floating button position across screens
static CCPoint g_floatingPos = {-1.f, -1.f};

// Helper to check if Safe Mode should block progress
bool isSafeModeActive() {
    auto mod = Mod::get();
    if (mod->getSettingValue<bool>("safe-mode")) return true;
    if (mod->getSettingValue<bool>("auto-safe-mode")) {
        if (mod->getSettingValue<bool>("noclip")) return true;
        if (mod->getSettingValue<bool>("jump-hack")) return true;
        if (mod->getSettingValue<bool>("no-spikes")) return true;
        if (std::abs(mod->getSettingValue<double>("speedhack") - 1.0) > 0.01) return true;
    }
    return false;
}

// =========================================================
// 0. DRAGGABLE FLOATING EARTH OVERLAY BUTTON
// =========================================================
class FloatingGDPlusButton : public CCLayer {
protected:
    CircleButtonSprite* m_sprite = nullptr;
    CCPoint m_touchStartPos;
    CCPoint m_btnStartPos;
    bool m_isDragging = false;
    bool m_touchingButton = false;

public:
    static FloatingGDPlusButton* create() {
        auto ret = new FloatingGDPlusButton();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool init() override {
        if (!CCLayer::init()) return false;

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto mod = Mod::get();

        // Default position: right side of screen
        if (g_floatingPos.x < 0.f || g_floatingPos.y < 0.f) {
            g_floatingPos = {winSize.width - 32.f, winSize.height * 0.65f};
        }

        // Sleek Earth/Globe icon inside a dark circle (Eclipse style)
        m_sprite = CircleButtonSprite::createWithSpriteFrameName(
            "gj_linkBtn_001.png", 1.15f, CircleBaseColor::DarkPurple, CircleBaseSize::Medium
        );
        m_sprite->setPosition(g_floatingPos);
        m_sprite->setScale(mod->getSettingValue<double>("floating-btn-scale"));
        m_sprite->setOpacity(mod->getSettingValue<int64_t>("floating-btn-opacity"));
        this->addChild(m_sprite, 10);

        // Enable high-priority touch handling so dragging works anywhere
        this->setTouchEnabled(true);
        this->setTouchMode(kCCTouchesOneByOne);
        CCDirector::sharedDirector()->getTouchDispatcher()->addTargetedDelegate(this, -500, true);

        this->scheduleUpdate();
        return true;
    }

    void onExit() override {
        CCDirector::sharedDirector()->getTouchDispatcher()->removeDelegate(this);
        CCLayer::onExit();
    }

    void update(float dt) override {
        auto mod = Mod::get();
        bool enabled = mod->getSettingValue<bool>("floating-btn");
        m_sprite->setVisible(enabled);
        if (enabled) {
            m_sprite->setScale(mod->getSettingValue<double>("floating-btn-scale"));
            m_sprite->setOpacity(mod->getSettingValue<int64_t>("floating-btn-opacity"));
        }
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        if (!m_sprite || !m_sprite->isVisible()) return false;

        CCPoint touchPos = this->convertTouchToNodeSpace(touch);
        CCRect bounds = m_sprite->boundingBox();
        bounds.origin.x -= 8.f;
        bounds.origin.y -= 8.f;
        bounds.size.width += 16.f;
        bounds.size.height += 16.f;

        if (bounds.containsPoint(touchPos)) {
            m_touchingButton = true;
            m_isDragging = false;
            m_touchStartPos = touchPos;
            m_btnStartPos = m_sprite->getPosition();
            m_sprite->setScale(Mod::get()->getSettingValue<double>("floating-btn-scale") * 0.9f);
            return true;
        }
        return false;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) override {
        if (!m_touchingButton) return;

        CCPoint touchPos = this->convertTouchToNodeSpace(touch);
        float dist = ccpDistance(m_touchStartPos, touchPos);

        if (dist > 8.f) {
            m_isDragging = true;
        }

        if (m_isDragging) {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            CCPoint delta = ccpSub(touchPos, m_touchStartPos);
            CCPoint newPos = ccpAdd(m_btnStartPos, delta);

            newPos.x = std::clamp(newPos.x, 22.f, winSize.width - 22.f);
            newPos.y = std::clamp(newPos.y, 22.f, winSize.height - 22.f);

            m_sprite->setPosition(newPos);
            g_floatingPos = newPos;
        }
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) override {
        if (!m_touchingButton) return;

        m_sprite->setScale(Mod::get()->getSettingValue<double>("floating-btn-scale"));
        if (!m_isDragging) {
            geode::openSettingsPopup(Mod::get());
        }
        m_touchingButton = false;
        m_isDragging = false;
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
        m_touchingButton = false;
        m_isDragging = false;
    }
};

// Attach floating Earth button to Main Menu, Gameplay, and Editor
void attachFloatingOverlay(CCNode* parent) {
    if (!parent->getChildByID("gd-plus-floating-overlay")) {
        auto overlay = FloatingGDPlusButton::create();
        overlay->setID("gd-plus-floating-overlay");
        overlay->setZOrder(9999);
        parent->addChild(overlay);
    }
}

class $modify(GDPlusMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        attachFloatingOverlay(this);
        return true;
    }
};

// =========================================================
// 1. PLAYLAYER: COIN COUNTER, MULTI-HUD, SAFE MODE, VISUALS
// =========================================================
class $modify(GDPlusPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* coinLabel = nullptr;
        CCLabelBMFont* infoHudLabel = nullptr;
        int collectedCoins = 0;
        int totalCoins = 0;
        int noclipDeaths = 0;
        int totalTicks = 0;
        int deathTicks = 0;
        int sessionJumps = 0;
        int frames = 0;
        float fpsTimer = 0.f;
        int currentFps = 60;
    };

    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) {
            return false;
        }

        attachFloatingOverlay(this);

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto mod = Mod::get();
        int opacity = mod->getSettingValue<int64_t>("hud-opacity");
        float scale = mod->getSettingValue<double>("hud-scale");

        m_fields->totalCoins = level->m_coins;
        m_fields->collectedCoins = 0;
        m_fields->noclipDeaths = 0;
        m_fields->totalTicks = 0;
        m_fields->deathTicks = 0;

        // Apply Speedhack
        float speed = mod->getSettingValue<double>("speedhack");
        CCDirector::sharedDirector()->getScheduler()->setTimeScale(speed);

        // Coin Counter HUD
        if (mod->getSettingValue<bool>("coin-hud")) {
            std::string initialText = fmt::format("Coins: 0/{}", m_fields->totalCoins);
            m_fields->coinLabel = CCLabelBMFont::create(initialText.c_str(), "bigFont.fnt");
            m_fields->coinLabel->setScale(scale * 0.75f);
            m_fields->coinLabel->setAnchorPoint({0.f, 1.f});
            m_fields->coinLabel->setPosition({12.f, winSize.height - 12.f});
            m_fields->coinLabel->setOpacity(opacity);
            m_fields->coinLabel->setZOrder(100);
            this->addChild(m_fields->coinLabel);
        }

        // Eclipse Multi-Stat HUD
        m_fields->infoHudLabel = CCLabelBMFont::create("", "chatFont.fnt");
        m_fields->infoHudLabel->setScale(scale);
        m_fields->infoHudLabel->setAnchorPoint({0.f, 1.f});
        float yOffset = mod->getSettingValue<bool>("coin-hud") ? (16.f + 24.f * scale) : 12.f;
        m_fields->infoHudLabel->setPosition({12.f, winSize.height - yOffset});
        m_fields->infoHudLabel->setOpacity(opacity);
        m_fields->infoHudLabel->setZOrder(100);
        this->addChild(m_fields->infoHudLabel);

        this->schedule(schedule_selector(GDPlusPlayLayer::updateHudStats));
        return true;
    }

    void updateHudStats(float dt) {
        auto mod = Mod::get();
        m_fields->totalTicks++;

        // Live Speedhack update
        float speed = mod->getSettingValue<double>("speedhack");
        CCDirector::sharedDirector()->getScheduler()->setTimeScale(speed);

        // Calculate FPS
        m_fields->frames++;
        m_fields->fpsTimer += dt;
        if (m_fields->fpsTimer >= 0.5f) {
            m_fields->currentFps = static_cast<int>(m_fields->frames / m_fields->fpsTimer);
            m_fields->frames = 0;
            m_fields->fpsTimer = 0.f;
        }

        // Toggle visibility options
        if (m_attemptLabel) {
            m_attemptLabel->setVisible(!mod->getSettingValue<bool>("hide-attempts"));
        }
        if (m_progressBar) {
            m_progressBar->setVisible(!mod->getSettingValue<bool>("hide-progress-bar"));
        }
        bool hidePlayer = mod->getSettingValue<bool>("hide-player");
        if (m_player1) m_player1->setVisible(!hidePlayer);
        if (m_player2) m_player2->setVisible(!hidePlayer);

        // Hide Practice Checkpoints
        if (m_checkpointArray && mod->getSettingValue<bool>("hide-checkpoints"))    {
            }
    }
    };

    
