#pragma once
#include "../experiments/Experiments.hpp"
#include "GuiStyle.hpp"
#include "MapLayers.hpp"
#include "MapCamera.hpp"
#include "../simulation/Showcase.hpp"
#include <filesystem>
#include <optional>
#include <functional>

std::optional<std::filesystem::path> ChooseBenchmarkCsv();
std::optional<std::filesystem::path> ImportPath();
std::optional<std::filesystem::path> ExportPath(const std::string& name);
ImTextureID CameraTexture(const solar::File* file);

class GuiApp
{
    friend struct GuiSmoke;
    friend struct GuiBenchmark;
    std::unique_ptr<solar::Simulator> sim;
    std::unique_ptr<solar::Experiment> experiment;
    solar::Config config;
    solar::Site newSite{3};
    solar::Vec offset{8000, 0}, velocity{0, 7.06};
    int selected = 1, peer = 2, body = 3, priority = 1, kind = 1, source = 0, mode = 0;
    int trialScenario = 0;
    enum Page
    {
        Hidden = -1,
        Order,
        Settings,
        Link,
        Weather,
        DecisionsPanel,
        Trials,
        Scenario,
        Node,
        Globe,
        Tasks,
        Journal,
        Files,
        Launch,
        AddSite
    };
    int page = Hidden, globe = 0, filter = 0;
    enum class Tool
    {
        Select,
        Request,
        Send,
        Connect
    };
    Tool tool = Tool::Select;
    solar::Id mission = 0, fileId = 0;
    bool sending = false, showClosed = false, autoCamera = false, autoSpeed = false, trails = true;
    int autoFrom = 0, autoTo = 0;
    bool observe = true, followView = true, followTime = true, returnScheme = false;
    mapview::Camera camera, returnView, previousView;
    double transition = 0, noticeUntil = 0, lastFailure = -1;
    std::string notice;
    void StartWatch(solar::Id id);
    void TrackCamera(bool enabled);
    double PlaybackRate() const;
    mapview::Camera NetworkView(double aspect) const;
    void MoveCamera(const mapview::Camera& target, double aspect, bool begin);
    ArraySequence<int> nearby;
    struct Endpoints
    {
        int from, to;
    };
    ArraySequence<Endpoints> hits;
    struct ChannelHits
    {
        int from = 0, to = 0, live = 0;
        ArraySequence<Endpoints> pairs;
    };
    void MapTools();
    void DrawLinks(const ArraySequence<ImVec2>& nodes, const ArraySequence<ImVec2>& centres,
                   const ArraySequence<int>& markers, const mapview::View& view, bool hover, ChannelHits& hit);
    bool showOrbits = true, trueSizes = false;
    int historyStage = 0;
    static constexpr solar::Kind stages[] = {solar::Kind::Block, solar::Kind::Command, solar::Kind::Manifest,
                                             solar::Kind::Ack};
    void Orbits(const mapview::View& view);
    void Trails(const mapview::View& view);
    std::optional<solar::Source> draft;
    std::optional<solar::Object> preview;
    float pull = .1f;
    bool aiming = false, stopWhenIdle = false;
    double measured = 0, sampled = 0, elapsed = 0;
    int deadline=24,lifetime=48,interval=24;
    float speed = 600;
    bool close=false,running=false,asteroid=false;
    solar::Playback playback;
    double radius=.01;
    char stationName[96] = "Станция", objectName[96] = "Аппарат";
    std::string error;
    std::function<void()> pending, pendingUi;
    bool singleStep=false;
    enum class Scene
    {
        Demo,
        Free,
        Failure,
        Benchmark
    };
    Scene scene = Scene::Demo;
    int nextScene = 0, layer = 0;
    bool pauseOnSend = false, highlight = false, connectNew = false, schematic = false;
    solar::Id failureTask = 0;
    mapview::Links mapLinks;
    void Reset(Scene mode = Scene::Demo);
    void StartFailure();
    void Toolbar();
    void Open(int panel);
    void SelectNode(int id);
    void SelectBody(int id);
    void Pick(Tool action);
    bool Eligible(int id) const;
    void Centre(int id);
    void StationCard();
    void BodyCard();
    void Missions();
    void FileList();
    void PlaceSite();
    void LaunchForm();
    void Aim(const mapview::View& view, bool hover);
    void UpdatePreview();
    void Watch(solar::Id task);
    void Follow(double aspect);
    void Save(int address, solar::Id id);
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
    bool PickStation(const char* label, int& address, bool all = false);
    void PickBody(const char* label,int& index);
public:
    GuiApp();
    static void ApplyTheme();
    bool ShouldClose() const { return close; }
    void RequestClose() { close=true; }
    void Poll();
    void Draw();
};
