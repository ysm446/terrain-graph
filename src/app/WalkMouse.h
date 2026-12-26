#pragma once

namespace tg {

// 歩行モードのマウス。見回しに使う（カーソルを隠して留める）か、放してパネルを触れるようにするかを決める。
// カーソルを実際に動かすのは Application::HandleWalkMode。
struct WalkMouse {
    static constexpr float kHideSeconds = 2.0f;     // ゲームパッドで歩いていて、これだけ触らなければカーソルを隠す
    static constexpr float kPadTakesOver = 0.5f;    // マウスをこれだけ動かしていなければ、ゲームパッドの操作でカーソルを放す

    struct Input {
        float seconds = 0.0f;
        bool toggle = false;        // Tab を押した
        bool hovered = false;       // カーソルがビューポートの上にある（パネルやメニューの上ではない）
        bool leftClicked = false;
        bool rightClicked = false;
        bool rightDown = false;
        bool moved = false;         // マウスが動いた
        bool pad = false;           // ゲームパッドを操作している
    };

    bool released = false;  // カーソルを放している
    bool dragging = false;  // 放したまま、右ドラッグで見回している
    bool active = false;    // いまカーソルを留めている
    float idle = 0.0f;      // 最後に動かしてからの時間（秒）
    int anchorX = 0, anchorY = 0;

    void Update(const Input& in) {
        idle = (in.moved || in.leftClicked || in.rightDown) ? 0.0f : idle + in.seconds;
        if (in.toggle) {
            released = !released;
            idle = 0.0f;
        } else if (released && in.hovered && in.leftClicked) {
            released = false;
        } else if (!released && in.pad && idle >= kPadTakesOver) {
            released = true;
            idle = kHideSeconds;  // 動かすまでは、出さない
        }
        dragging = released && in.rightDown && (dragging || (in.hovered && in.rightClicked));
    }

    bool Looking() const { return !released || dragging; }
    // 放している間のカーソルを隠すか。
    bool Hidden(bool playingWithPad, bool hovered) const { return released && playingWithPad && hovered && idle >= kHideSeconds; }
};

}  // namespace tg
