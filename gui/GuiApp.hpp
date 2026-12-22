#pragma once
#include "../experiments/Experiments.hpp"
#include "GuiStyle.hpp"
#include <filesystem>
#include <optional>
#include <functional>

std::optional<std::filesystem::path> ChooseBenchmarkCsv();
std::optional<std::filesystem::path> ImportPath();
std::optional<std::filesystem::path> ExportPath(const std::string& name);
std::filesystem::path KernelFolder();

class GuiApp
{
    friend struct GuiSmoke;
    std::unique_ptr<solar::Simulator> sim;
    std::unique_ptr<solar::Experiment> experiment;
    solar::Config config;
    solar::Site newSite{3};
    solar::Vec offset{8000,0,0},velocity{0,7.06,0};
    int selected=1,peer=2,body=3,target=3,priority=1,kind=1,source=0,mode=0;
    int trialScenario=0;
    int page=0,focus=0;
    int deadline=24,lifetime=48,interval=24;
    float speed=600,scale=1;
    ImVec2 pan{};
    bool close=false,running=false,asteroid=false;
    double budget=0,radius=.01;
    char date[32]="2027-03-01",stationName[96]="Станция",objectName[96]="Аппарат";
    std::string error;
    std::function<void()> pending;
    void Reset();
    void Toolbar();
    void Map();
    void Timeline();
    void Stations();
    void Channels();
    void Jobs();
    void Environment();
    void Comparison();
    void Decisions();
    void Setup();
    void ValidateSelection();
    void PickStation(const char* label,int& address,bool all=false);
    void PickBody(const char* label,int& index);
public:
    GuiApp();
    static void ApplyTheme();
    bool ShouldClose() const { return close; }
    void RequestClose() { close=true; }
    void Poll();
    void Draw();
};
