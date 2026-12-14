// StartPos Segments
// Adds a button to the pause menu that opens a list of every segment between
// start positions: 0% -> SP1, SP1 -> SP2, ... , lastSP -> 100%.
// Tap a row to copy that range, or use "Copy All" to copy the whole list.

#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/ScrollLayer.hpp>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

using namespace geode::prelude;

// ---------------------------------------------------------------------------
// Data
// ---------------------------------------------------------------------------

namespace {
	constexpr int STARTPOS_OBJECT_ID = 31;
	constexpr float EPSILON = 0.0005f; // in percent

	struct Segment {
		std::string fromName; // "Start" or "SP 3"
		std::string toName;   // "SP 4" or "End"
		float fromPercent = 0.f;
		float toPercent = 0.f;
		float fromX = 0.f;
		float toX = 0.f;

		float length() const { return toPercent - fromPercent; }
	};

	struct SegmentResult {
		std::vector<Segment> segments;
		size_t startPosCount = 0;
		std::string error; // empty on success
	};

	std::string fmtPercent(float value, int decimals) {
		return fmt::format("{:.{}f}%", value, decimals);
	}

	std::string segmentTitle(Segment const& s) {
		return s.fromName + " -> " + s.toName;
	}

	std::string segmentRange(Segment const& s, int decimals) {
		return fmtPercent(s.fromPercent, decimals) + " - " + fmtPercent(s.toPercent, decimals);
	}

	std::string segmentLine(Segment const& s, int decimals) {
		return segmentTitle(s) + ": " + segmentRange(s, decimals) +
			" (" + fmtPercent(s.length(), decimals) + ")";
	}

	// ---- level string fallback -------------------------------------------

	std::vector<std::string_view> splitView(std::string_view s, char delim) {
		std::vector<std::string_view> out;
		size_t start = 0;
		while (start <= s.size()) {
			size_t pos = s.find(delim, start);
			if (pos == std::string_view::npos) {
				out.push_back(s.substr(start));
				break;
			}
			out.push_back(s.substr(start, pos - start));
			start = pos + 1;
		}
		return out;
	}

	// Reads the start pos X positions straight out of the level string.
	// Used only if scanning the live objects finds nothing.
	std::vector<float> startPosXFromLevelString(GJGameLevel* level) {
		std::vector<float> xs;
		if (!level) return xs;

		std::string data = level->m_levelString;
		if (data.empty()) return xs;

		// Compressed level strings are gzip + base64 ("H4sI..."), raw ones start with the header.
		if (data.rfind("H4sI", 0) == 0) {
			std::string decompressed = ZipUtils::decompressString(data, false, 11);
			data = std::move(decompressed);
		}

		for (auto chunk : splitView(data, ';')) {
			// object strings always start with key 1 (object id)
			if (!chunk.starts_with("1,31,")) continue;

			auto tokens = splitView(chunk, ',');
			for (size_t i = 0; i + 1 < tokens.size(); i += 2) {
				if (tokens[i] == "2") {
					std::string value(tokens[i + 1]);
					xs.push_back(std::strtof(value.c_str(), nullptr));
					break;
				}
			}
		}
		return xs;
	}

	// ---- start pos collection --------------------------------------------

	std::vector<float> collectStartPosX(GJBaseGameLayer* gl) {
		std::vector<float> xs;

		if (gl->m_objects) {
			for (auto obj : CCArrayExt<GameObject*>(gl->m_objects)) {
				if (obj && obj->m_objectID == STARTPOS_OBJECT_ID) {
					xs.push_back(obj->getPositionX());
				}
			}
		}

		if (xs.empty()) {
			xs = startPosXFromLevelString(gl->m_level);
		}

		std::sort(xs.begin(), xs.end());
		return xs;
	}

	SegmentResult computeSegments(GJBaseGameLayer* gl, bool hideEmpty) {
		SegmentResult result;

		float levelLength = gl->m_levelLength;
		if (levelLength <= 1.f) {
			result.error = "Couldn't work out the level length, so percentages can't be calculated.";
			return result;
		}

		auto xs = collectStartPosX(gl);
		result.startPosCount = xs.size();
		if (xs.empty()) {
			result.error = "This level has no start positions.";
			return result;
		}

		// bounds: 0%, every SP, 100%
		std::vector<float> boundX;
		std::vector<std::string> names;
		boundX.push_back(0.f);
		names.push_back("Start");
		for (size_t i = 0; i < xs.size(); i++) {
			boundX.push_back(xs[i]);
			names.push_back(fmt::format("SP {}", i + 1));
		}
		boundX.push_back(levelLength);
		names.push_back("End");

		auto toPercent = [&](float x) {
			return std::clamp(x / levelLength * 100.f, 0.f, 100.f);
		};

		for (size_t i = 0; i + 1 < boundX.size(); i++) {
			Segment seg;
			seg.fromName = names[i];
			seg.toName = names[i + 1];
			seg.fromX = boundX[i];
			seg.toX = boundX[i + 1];
			seg.fromPercent = toPercent(seg.fromX);
			seg.toPercent = toPercent(seg.toX);

			if (hideEmpty && seg.length() < EPSILON) continue;
			result.segments.push_back(std::move(seg));
		}
		return result;
	}

	void copyToClipboard(std::string const& text, char const* message) {
		utils::clipboard::write(text);
		Notification::create(message, NotificationIcon::Success, 1.f)->show();
	}
}

// ---------------------------------------------------------------------------
// Popup
// ---------------------------------------------------------------------------

class SegmentsPopup : public Popup {
protected:
	std::vector<Segment> m_segments;
	int m_decimals = 2;

	static constexpr float POPUP_W = 380.f;
	static constexpr float POPUP_H = 280.f;
	static constexpr float LIST_W = 340.f;
	static constexpr float LIST_H = 170.f;
	static constexpr float ROW_W = 322.f;
	static constexpr float ROW_H = 38.f;
	static constexpr float GAP = 4.f;
	static constexpr float PAD = 4.f;

	bool init(std::vector<Segment> segments, size_t startPosCount, int decimals) {
		if (!Popup::init(POPUP_W, POPUP_H)) return false;

		m_segments = std::move(segments);
		m_decimals = decimals;

		this->setTitle("StartPos Segments");

		// subtitle
		auto info = CCLabelBMFont::create(
			fmt::format("{} start pos  -  {} segments", startPosCount, m_segments.size()).c_str(),
			"chatFont.fnt"
		);
		info->setScale(.7f);
		info->setOpacity(190);
		m_mainLayer->addChildAtPosition(info, Anchor::Top, {0.f, -42.f});

		// list background
		auto listBg = CCScale9Sprite::create("square02b_001.png", {0.f, 0.f, 80.f, 80.f});
		listBg->setColor({0, 0, 0});
		listBg->setOpacity(90);
		listBg->setContentSize({LIST_W + 10.f, LIST_H + 10.f});
		m_mainLayer->addChildAtPosition(listBg, Anchor::Center, {0.f, -3.f});

		// scrolling list
		auto scroll = ScrollLayer::create(CCSize{LIST_W, LIST_H});
		scroll->setAnchorPoint({.5f, .5f});
		scroll->ignoreAnchorPointForPosition(false);
		scroll->setTouchEnabled(true);

		size_t n = m_segments.size();
		float contentH = std::max(
			LIST_H, PAD * 2.f + static_cast<float>(n) * ROW_H + static_cast<float>(n > 0 ? n - 1 : 0) * GAP
		);
		scroll->m_contentLayer->setContentSize({LIST_W, contentH});

		auto menu = CCMenu::create();
		menu->setPosition({0.f, 0.f});
		menu->setContentSize({LIST_W, contentH});
		scroll->m_contentLayer->addChild(menu);

		for (size_t i = 0; i < n; i++) {
			auto row = this->createRow(m_segments[i], i % 2 == 0);
			auto item = CCMenuItemSpriteExtra::create(row, nullptr, this, menu_selector(SegmentsPopup::onRow));
			item->setTag(static_cast<int>(i));
			item->setPosition({
				LIST_W / 2.f,
				contentH - PAD - ROW_H / 2.f - static_cast<float>(i) * (ROW_H + GAP)
			});
			menu->addChild(item);
		}

		scroll->moveToTop();
		m_mainLayer->addChildAtPosition(scroll, Anchor::Center, {0.f, -3.f});

		// copy all button
		auto copySpr = ButtonSprite::create("Copy All");
		auto copyBtn = CCMenuItemSpriteExtra::create(copySpr, this, menu_selector(SegmentsPopup::onCopyAll));
		m_buttonMenu->addChildAtPosition(copyBtn, Anchor::Bottom, {0.f, 24.f});

		geode::cocos::handleTouchPriority(this);
		return true;
	}

	CCNode* createRow(Segment const& seg, bool alt) {
		auto bg = CCScale9Sprite::create("square02b_001.png", {0.f, 0.f, 80.f, 80.f});
		// same two browns the in-game lists use
		bg->setColor(alt ? ccColor3B{161, 88, 44} : ccColor3B{194, 114, 62});
		bg->setContentSize({ROW_W, ROW_H});

		auto title = CCLabelBMFont::create(segmentTitle(seg).c_str(), "bigFont.fnt");
		title->setAnchorPoint({0.f, .5f});
		title->setPosition({10.f, ROW_H * .70f});
		limitNodeWidth(title, 170.f, .45f, .2f);
		bg->addChild(title);

		auto range = CCLabelBMFont::create(segmentRange(seg, m_decimals).c_str(), "goldFont.fnt");
		range->setAnchorPoint({0.f, .5f});
		range->setPosition({10.f, ROW_H * .28f});
		limitNodeWidth(range, 170.f, .5f, .2f);
		bg->addChild(range);

		auto lenCaption = CCLabelBMFont::create("length", "chatFont.fnt");
		lenCaption->setAnchorPoint({1.f, .5f});
		lenCaption->setPosition({ROW_W - 10.f, ROW_H * .78f});
		lenCaption->setScale(.55f);
		lenCaption->setOpacity(200);
		bg->addChild(lenCaption);

		auto len = CCLabelBMFont::create(fmtPercent(seg.length(), m_decimals).c_str(), "bigFont.fnt");
		len->setAnchorPoint({1.f, .5f});
		len->setPosition({ROW_W - 10.f, ROW_H * .36f});
		limitNodeWidth(len, 110.f, .5f, .2f);
		bg->addChild(len);

		return bg;
	}

	void onRow(CCObject* sender) {
		size_t i = static_cast<size_t>(static_cast<CCNode*>(sender)->getTag());
		if (i >= m_segments.size()) return;
		copyToClipboard(segmentRange(m_segments[i], m_decimals), "Range copied");
	}

	void onCopyAll(CCObject*) {
		std::string text;
		for (auto const& seg : m_segments) {
			text += segmentLine(seg, m_decimals);
			text += "\n";
		}
		copyToClipboard(text, "List copied");
	}

public:
	static SegmentsPopup* create(std::vector<Segment> segments, size_t startPosCount, int decimals) {
		auto ret = new SegmentsPopup();
		if (ret->init(std::move(segments), startPosCount, decimals)) {
			ret->autorelease();
			return ret;
		}
		delete ret;
		return nullptr;
	}
};

// ---------------------------------------------------------------------------
// Pause menu button
// ---------------------------------------------------------------------------

class $modify(SegmentsPauseLayer, PauseLayer) {
	void customSetup() {
		PauseLayer::customSetup();

		auto label = CCLabelBMFont::create("SP", "bigFont.fnt");
		label->setScale(.6f);
		auto spr = CircleButtonSprite::create(label, CircleBaseColor::Green, CircleBaseSize::Small);
		auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(SegmentsPauseLayer::onSegments));
		btn->setID("segments-button"_spr);

		if (auto menu = this->getChildByID("right-button-menu")) {
			menu->addChild(btn);
			menu->updateLayout();
		}
		else {
			// no node IDs available: fall back to our own menu
			auto winSize = CCDirector::get()->getWinSize();
			auto fallback = CCMenu::create();
			fallback->setPosition({winSize.width - 30.f, 90.f});
			fallback->addChild(btn);
			btn->setPosition({0.f, 0.f});
			this->addChild(fallback);
		}
	}

	void onSegments(CCObject*) {
		auto gl = GJBaseGameLayer::get();
		if (!gl) return;

		auto mod = Mod::get();
		int decimals = static_cast<int>(mod->getSettingValue<int64_t>("decimals"));
		bool hideEmpty = mod->getSettingValue<bool>("hide-empty");

		auto result = computeSegments(gl, hideEmpty);
		if (!result.error.empty()) {
			FLAlertLayer::create("StartPos Segments", result.error, "OK")->show();
			return;
		}

		SegmentsPopup::create(std::move(result.segments), result.startPosCount, decimals)->show();
	}
};
