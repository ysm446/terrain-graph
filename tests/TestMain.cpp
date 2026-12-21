// テストの入口。領域ごとの関数を順に呼ぶだけ。
//
// 対象は「スクリーンショットでは確認できないもの」。
// UI の相互作用（ドラッグ、ホバー）、アンドゥ履歴の段のまとめ方、
// フレームレート上限の待ち時間。

#include "TestSupport.h"

void RunAtmosphereIntegrationTests();
void RunCloudScatteringTests();
void RunFrameLimiterTests();
void RunNodeGraphTests();
void RunRoadPathTests();
void RunPathFitTests();
void RunGraphLayoutTests();
void RunMultiScaleBreachingTests();
void RunUiInteractionTests();
void RunUndoHistoryTests();
void RunShadowCascadeTests();
void RunStarCatalogTests();
void RunEphemerisTests();
void RunWalkModeTests();

int main() {
    RunAtmosphereIntegrationTests();
    RunCloudScatteringTests();
    RunUiInteractionTests();
    RunUndoHistoryTests();
    RunShadowCascadeTests();
    RunStarCatalogTests();
    RunEphemerisTests();
    RunFrameLimiterTests();
    RunNodeGraphTests();
    RunRoadPathTests();
    RunPathFitTests();
    RunGraphLayoutTests();
    RunMultiScaleBreachingTests();
    RunWalkModeTests();

    std::printf("\n%s\n", (tg::tests::g_failures == 0) ? "すべて成功" : "失敗あり");
    return (tg::tests::g_failures == 0) ? 0 : 1;
}
