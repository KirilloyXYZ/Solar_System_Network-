#include "../gui/GuiApp.hpp"
#include <iostream>

std::optional<std::filesystem::path> ChooseBenchmarkCsv() { return {}; }
std::optional<std::filesystem::path> ImportPath() { return {}; }
std::optional<std::filesystem::path> ExportPath(const std::string&) { return {}; }
std::filesystem::path KernelFolder() { return "data/kernels"; }

struct GuiSmoke
{
    static void Test()
    {
        GuiApp app;
        auto& io=ImGui::GetIO();
        for (auto size:{ImVec2{850,610},ImVec2{1370,848}})
        {
            io.DisplaySize=size;
            for (int page=0;page<7;++page)
            {
                app.page=page;
                for (int kind=0;kind<3;++kind)
                {
                    app.kind=kind;
                    app.Poll();
                    ImGui::NewFrame();
                    app.Draw();
                    ImGui::Render();
                    if (!app.error.empty()) throw std::runtime_error(app.error);
                    auto data=ImGui::GetDrawData();
                    if (!data || data->TotalVtxCount<100) throw std::runtime_error("Empty frame");
                }
            }
        }
    }
};

int main()
{
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;
    GuiApp::ApplyTheme();
    static const ImWchar ranges[]={32,255,0x3b1,0x3b1,0x400,0x4ff,0x2013,0x2013,0x2116,0x2116,0};
    if (!io.Fonts->AddFontFromFileTTF("gui/assets/DroidSans.ttf",15,nullptr,ranges)) return 1;
    unsigned char* pixels=nullptr;
    int w=0,h=0;
    io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    GuiSmoke::Test();
    ImGui::DestroyContext();
    std::cout<<"GUI smoke tests passed\n";
}
