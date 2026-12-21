#include "../src/app_state.h"
#include "../src/db/database.h"
#include "../src/i18n/i18n.h"
#include "../src/ui/frame_renderer.h"
#include <imgui_internal.h>
#include <implot.h>
#include <cassert>
#include <cstring>

int main() {
    ImGui::CreateContext();
    ImPlot::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(960, 440);
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    auto& db = sc2::Database::Instance();
    assert(db.Open(":memory:"));
    sc2::ReplayRecord record;
    record.file_path = "test.SC2Replay";
    record.file_mtime = 1738756800;
    record.game_date = "2025-02-05 12:00";
    record.map_name = "Dead of Night";
    record.duration_seconds = 800;
    record.difficulty = "Brutal";
    record.region = "CN";
    record.result = "Victory";
    record.p1.name = "Me";
    record.p2.name = "Ally";
    db.SaveReplay(record);
    auto& state = sc2::AppState::Instance();
    sc2::I18n::Init("en_US");
    auto frame = [&](int tab) {
        state.active_tab = tab;
        ImGui::NewFrame();
        sc2::FrameRenderer::RenderFrame();
        ImGui::Render();
        for (auto* w : ImGui::GetCurrentContext()->Windows)
            if (w->Active && w->ParentWindow == ImGui::FindWindowByName("MainWindow") &&
                std::strstr(w->Name, "TabContent")) return w;
        return static_cast<ImGuiWindow*>(nullptr);
    };

    for (int i = 0; i < 4; ++i) frame(0);
    auto* settings = frame(0);
    assert(settings && settings->ScrollbarY && settings->ScrollMax.y > 0);
    assert(!(settings->Flags & ImGuiWindowFlags_NoScrollWithMouse));
    const float top = settings->Pos.y;
    io.AddMousePosEvent(settings->Pos.x + 30, top + 40);
    frame(0);
    io.AddMouseWheelEvent(0, -2);
    frame(0);
    assert(settings->Scroll.y > 0 && settings->Pos.y == top);
    ImGui::SetScrollY(settings, settings->ScrollMax.y);
    frame(0);
    assert(settings->Scroll.y == settings->ScrollMax.y);

    for (int tab = 1; tab <= 4; ++tab) {
        for (int i = 0; i < 4; ++i) frame(tab);
        auto* page = frame(tab);
        assert(page && page != settings && page->Scroll.y == 0);
        assert(page->Size.y > 200);
    }
    auto* stats = frame(4);
    for (auto label : {"Difficulty & Regions", "My Commanders", "Allied Commanders", "Career Summary"}) {
        ImGui::ActivateItemByID(stats->GetID(sc2::TR(label)));
        for (int i = 0; i < 5; ++i) frame(4);
    }
    assert(stats->ScrollbarY && stats->ScrollMax.y > 0);
    assert(frame(0)->Scroll.y > 0);
    io.DisplaySize = ImVec2(720, 330);
    ImGui::GetStyle().FontScaleMain = 1.5f;
    for (int tab = 0; tab <= 4; ++tab) {
        for (int i = 0; i < 5; ++i) frame(tab);
        auto* page = frame(tab);
        assert(page && page->Size.y > 0);
        assert(page->ContentSize.y <= page->InnerRect.GetHeight() || page->ScrollbarY);
    }
    db.Close();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
}
