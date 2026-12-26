#pragma once

#include <Windows.h>
#include <Xinput.h>

#include <algorithm>
#include <cmath>

namespace tg {

// XInput の生の値を歩行モードと運転モードの操作量に変換する。右スティックとズームは毎秒の量。
struct WalkPadInput {
    float right = 0, forward = 0;
    float yaw = 0, pitch = 0, zoom = 0;
    float run = 0;
    float brake = 0;  // 左トリガー（運転）
    bool fast = false, exit = false, jump = false;
    bool handbrake = false, view = false, recover = false;  // 運転: A を押している間、LB、X（歩行では、X で車を呼ぶ）
    bool board = false;                                     // Y（乗る・降りる）
    bool lamps = false;                                     // 十字キー左（運転: 前照灯）

    bool Active() const {
        return right != 0 || forward != 0 || yaw != 0 || pitch != 0 || zoom != 0 || run != 0 || brake != 0 || fast || exit || jump ||
               handbrake || view || recover || board || lamps;
    }
};

class WalkGamepad {
public:
    // 接続中はその 1 台だけ読む。空きスロットの照会は重いので未接続時は間隔を空ける。
    template <typename ReadState>
    WalkPadInput Poll(float dt, ReadState readState) {
        XINPUT_STATE state{};
        if (m_index < XUSER_MAX_COUNT) {
            if (readState(m_index, &state) == ERROR_SUCCESS) return Decode(state.Gamepad);
            m_index = XUSER_MAX_COUNT;
        }
        m_retry -= dt;
        if (m_retry > 0.0f) return {};
        for (DWORD index = 0; index < XUSER_MAX_COUNT; ++index) {
            if (readState(index, &state) != ERROR_SUCCESS) continue;
            m_index = index;
            m_exitHeld = m_jumpHeld = m_viewHeld = m_recoverHeld = m_boardHeld = m_lampsHeld = true;  // 接続・復帰時に押しっぱなしの B で終了せず、A で跳ばない。
            return Decode(state.Gamepad);
        }
        m_retry = 1.0f;
        return {};
    }

    bool Connected() const { return m_index < XUSER_MAX_COUNT; }

private:
    // 円形のデッドゾーンを除いて 0〜1 に戻し、斜めでも最大速度を超えないようにする。
    static void Stick(float x, float y, float deadZone, bool curved, float& outX, float& outY) {
        const float length = std::hypot(x, y);
        if (length <= deadZone) return;
        const float amount = std::min(1.0f, (length - deadZone) / (32767.0f - deadZone));
        const float scale = (curved ? amount * amount : amount) / length;
        outX = x * scale;
        outY = y * scale;
    }

    WalkPadInput Decode(const XINPUT_GAMEPAD& pad) {
        WalkPadInput input;
        Stick(pad.sThumbLX, pad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE, false, input.right, input.forward);
        Stick(pad.sThumbRX, pad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, true, input.yaw, input.pitch);
        input.yaw *= -3.2f;
        input.pitch *= -2.1f;
        const auto trigger = [](BYTE value) {
            return std::max(0.0f, (value - XINPUT_GAMEPAD_TRIGGER_THRESHOLD) / (255.0f - XINPUT_GAMEPAD_TRIGGER_THRESHOLD));
        };
        input.run = trigger(pad.bRightTrigger);
        input.brake = trigger(pad.bLeftTrigger);
        input.fast = (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
        if (pad.wButtons & XINPUT_GAMEPAD_DPAD_UP) input.zoom += 10.0f;
        if (pad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) input.zoom -= 10.0f;
        const bool held = (pad.wButtons & XINPUT_GAMEPAD_B) != 0;
        input.exit = held && !m_exitHeld;
        m_exitHeld = held;
        const bool jumpHeld = (pad.wButtons & XINPUT_GAMEPAD_A) != 0;
        input.jump = jumpHeld && !m_jumpHeld;
        m_jumpHeld = jumpHeld;
        input.handbrake = jumpHeld;
        const bool viewHeld = (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
        input.view = viewHeld && !m_viewHeld;
        m_viewHeld = viewHeld;
        const bool recoverHeld = (pad.wButtons & XINPUT_GAMEPAD_X) != 0;
        input.recover = recoverHeld && !m_recoverHeld;
        m_recoverHeld = recoverHeld;
        const bool boardHeld = (pad.wButtons & XINPUT_GAMEPAD_Y) != 0;
        input.board = boardHeld && !m_boardHeld;
        m_boardHeld = boardHeld;
        const bool lampsHeld = (pad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) != 0;
        input.lamps = lampsHeld && !m_lampsHeld;
        m_lampsHeld = lampsHeld;
        return input;
    }

    DWORD m_index = XUSER_MAX_COUNT;
    float m_retry = 0.0f;
    bool m_exitHeld = false, m_jumpHeld = false, m_viewHeld = false, m_recoverHeld = false, m_boardHeld = false, m_lampsHeld = false;
};

}  // namespace tg
