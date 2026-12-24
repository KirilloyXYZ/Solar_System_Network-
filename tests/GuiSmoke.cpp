#include "../gui/GuiApp.hpp"
#include <iostream>
#include "../network/Science.hpp"
#include "GuiBenchmark.hpp"

std::optional<std::filesystem::path> ChooseBenchmarkCsv() { return {}; }
std::optional<std::filesystem::path> ImportPath() { return {}; }
std::optional<std::filesystem::path> ExportPath(const std::string&) { return {}; }

ImTextureID CameraTexture(const solar::File*)
{
    return 0;
}

struct GuiSmoke
{
    static void Require(bool ok, const char* description)
    {
        if (!ok) throw std::runtime_error(description);
    }
    static void Layers()
    {
        solar::Graph g;
        g.AddVertex(1, 1);
        g.AddVertex(2, 2);
        mapview::Links view;
        g.AddArc(2, 1, {});
        Require(view.Visible(g).GetLength() == 1, "Single reverse arc");
        g.AddArc(1, 2, {});
        Require(view.Visible(g).GetLength() == 1 && g.GetArcCount() == 2, "Reciprocal pair");
        g.SetArcActive(2, 1, false);
        Require(view.Visible(g).GetLength() == 1, "Single forward arc");
        auto& pair = view.Visible(g, true).Get(0);
        Require(pair.forward && !pair.back && pair.reciprocal, "One of two directions is down");
        g.SetVertexActive(1, false);
        Require(!view.Visible(g).GetLength(), "No contact");
        solar::Attempt a;
        a.hop.tx = {1, 5};
        a.hop.rx = {11, 15};
        a.frame = "0123456789";
        auto mid = mapview::Signal(a, 7);
        Require(!mapview::Signal(a, 0) && mid && mid->front == .6f && mid->tail == .2f && !mid->receiving,
                "Light time");
        a.received = 1;
        Require(mapview::Signal(a, 12)->receiving && !mapview::Signal(a, 15), "Reception bounds");
        a.broken = a.txStopped = true;
        Require(!mapview::Signal(a, 7), "No emitted bytes");
        a.emitted = 5;
        Require(mapview::Signal(a, 7)->tail == .4f && !mapview::Signal(a, 13), "Interrupted trailing edge");
        a.rxStopped = true;
        Require(!mapview::Signal(a, 12), "Lost receiver");
    }
    static void Observation(GuiApp& app)
    {
        using namespace solar;
        app.Reset();
        auto& world = app.sim->Net().Environment();
        Require(world.Primary(Natural, 0) == 3 && world.Primary(Natural + 1, 0) == 9 &&
                    world.Primary(Natural + 2, 0) == 4,
                "Relay parents");
        for (int i = 1; i < world.Count(); ++i)
        {
            auto body = world.At(i, 0);
            int host = world.Primary(i, 0);
            auto parent = world.At(host, 0);
            auto p = body.p - parent.p;
            auto ellipse = mapview::Ellipse::From(p, body.v - parent.v,
                                                  Bodies[host].mu + (i < Natural ? Bodies[i].mu : 0));
            Require(ellipse && (ellipse->Point(0) - p).Length() < 1e-4 &&
                        (ellipse->Point(2 * Pi) - p).Length() < 1e-4,
                    "Orbit closes at the actual position");
        }
        Require(!mapview::Ellipse::From({1, 0}, {0, 2}, 1), "No fictitious closed escape path");
        auto mars = Camera(world, app.sim->Net().Get(5).site, 4, 0);
        auto ceres = Camera(world, app.sim->Net().Get(8).site, 16, 0);
        auto orbit = Camera(world, app.sim->Net().Get(6).site, 4, 0);
        Require(CameraImage(mars) && CameraImage(ceres) && CameraImage(orbit) && mars != ceres && orbit != mars,
                "Camera depends on the observer");
        auto& io = ImGui::GetIO();
        float delta = io.DeltaTime;
        io.DeltaTime = .05f;
        app.camera.Frame(4, 123456);
        app.schematic = true;
        app.speed = 50000;
        app.StartWatch(Showcase::RequestImage(*app.sim));
        bool framed = false, visible = false;
        int firstFrames = 0, movingFrames = 0;
        for (int i = 0; i < 3000 && app.autoSpeed; ++i)
        {
            auto previousSpan = app.camera.span;
            GuiBenchmark::Frame(app);
            auto& attempt = app.sim->Active();
            if (app.transition > 0)
            {
                Require(attempt && app.playback.Time() == attempt->hop.tx.begin, "Hold signal during pan");
                Require(std::abs(std::log(app.camera.span / previousSpan)) < .3, "Bound zoom per frame");
                ++movingFrames;
            }
            if (!attempt || attempt->job.Local() || attempt->job.kind != Kind::Command ||
                attempt->hop.from != 1)
                continue;
            framed |= app.autoCamera && !app.schematic && !app.transition && app.camera.span < 100000;
            if (app.playback.Time() > attempt->hop.tx.begin && mapview::Signal(*attempt, app.playback.Time()))
            {
                ++firstFrames;
                visible |= app.playback.Time() > attempt->hop.rx.begin * .5;
            }
        }
        io.DeltaTime = delta;
        Require(movingFrames > 40 && framed, "Smooth camera travel between hops");
        Require(visible && firstFrames >= 115 && firstFrames <= 125, "Six-second first signal");
        Require(std::isfinite(app.sim->Transport().Lookup(app.mission).confirmed) && !app.autoCamera &&
                    !app.autoSpeed && app.speed == 50000 && app.schematic && app.camera.focus == 4 &&
                    app.camera.span == 123456,
                "Restore map and tempo after acknowledgement");
        app.Reset();
        app.running = false;
        app.followView = false;
        app.StartWatch(Showcase::RequestImage(*app.sim));
        GuiBenchmark::Frame(app);
        Require(!app.autoCamera && app.autoSpeed && app.playback.Time() == 0,
                "Pause and independent camera opt-out");
        app.followView = true;
        app.observe = false;
        app.StartWatch(Showcase::RequestImage(*app.sim));
        Require(!app.autoCamera && !app.autoSpeed, "No tracking on opt-out");
        app.observe = true;
    }
    static void Demo(GuiApp& app)
    {
        using namespace solar;
        app.pauseOnSend = true;
        app.StartFailure();
        Require(app.schematic && app.autoSpeed && !app.autoCamera, "Failure starts in auto tempo on the graph");
        app.autoSpeed = false;
        app.speed = 50000;
        bool primary = false, rerouted = false, forwarded = false, ack = false;
        for (int i = 0; i < 500 && app.playback.Time() < 2000; ++i)
        {
            app.layer = i % 4;
            app.page = i % 7;
            GuiBenchmark::Frame(app);
            if (app.running) continue;
            auto& a = app.sim->Active();
            Require(a && !a->job.Local() && app.playback.Time() == a->hop.tx.begin, "Autopause boundary");
            auto& h = a->hop;
            primary |= h.from == 1 && h.to == 2;
            rerouted |= h.from == 1 && h.to == 4 && app.notice.find("Обход") != std::string::npos;
            forwarded |= h.from == 4 && h.to == 6;
            ack |= a->job.kind == Kind::Ack && h.to == 5;
            double delay = h.rx.begin - h.tx.begin;
            auto p = mapview::Signal(*a, h.tx.begin + delay * .5);
            Require(p && std::abs(p->front - .5) < 1e-5 && !p->receiving, "Real hop direction and light time");
            app.running = true;
        }
        Require(!app.autoSpeed && primary && rerouted && forwarded && ack && app.playback.Time() >= 2000,
                "Full GUI replay at manual speed");
        Require(std::abs(app.sim->Transport().results.Get(0).delivered - 1503.55) < .01,
                "Planar failure delivery timing");
        const double pausedDelivery = app.sim->Transport().results.Get(0).delivered;
        app.pauseOnSend = false;
        app.StartFailure();
        int moving = 0, hops = 0;
        for (int i = 0; i < 5000 && app.autoSpeed; ++i)
        {
            GuiBenchmark::Frame(app);
            Require(app.schematic && !app.autoCamera, "Failure keeps the graph visible");
            if (auto& a = app.sim->Active(); a && !a->job.Local())
            {
                auto pulse = mapview::Signal(*a, app.playback.Time());
                if (pulse && pulse->front > .1f && pulse->front < .9f) ++moving;
            }
            else if (moving)
            {
                Require(moving >= 10, "Pulse crossed the link too quickly");
                ++hops;
                moving = 0;
            }
        }
        // One failed command, then three hops each for command, manifest, two blocks and ACK.
        Require(hops == 16 && std::isfinite(app.sim->Transport().Lookup(app.mission).confirmed),
                "Every failure demo hop was visible through acknowledgement");
        Require(app.sim->Transport().results.Get(0).delivered == pausedDelivery,
                "Continuous and paused replay agree");
        app.Reset(GuiApp::Scene::Free);
        Require(app.sim->Net().Stations().GetLength() == 1 && !app.sim->Net().Current().GetArcCount(),
                "Free network");
        GuiBenchmark::Frame(app);
    }
    static void Interaction(GuiApp& app)
    {
        using namespace solar;
        app.Reset();
        Require(app.running && !app.schematic && app.page == GuiApp::Hidden, "Map startup");
        app.running = false;
        // Exercise a real ImGui click on the leftmost station of the overview diagram.
        auto& io = ImGui::GetIO();
        app.schematic = true;
        GuiBenchmark::Frame(app);
        auto click = [&](float x, float y)
        {
            io.AddMousePosEvent(x, y);
            GuiBenchmark::Frame(app);
            io.AddMouseButtonEvent(0, true);
            GuiBenchmark::Frame(app);
            io.AddMouseButtonEvent(0, false);
            GuiBenchmark::Frame(app);
        };
        click(237, 441);
        Require(app.selected == 1 && app.page == GuiApp::Node, "Click station");
        app.schematic = false;
        app.Open(GuiApp::Hidden);
        GuiBenchmark::Frame(app);
        app.camera.Frame(3, 4 * AU);
        click(685, 441);
        app.camera = {};
        Require(app.globe == 3 && app.page == GuiApp::Globe && app.nearby.GetLength() >= 4, "Earth group");
        app.SelectNode(1);
        app.Pick(GuiApp::Tool::Request);
        Require(!app.Eligible(2) && app.Eligible(5), "Highlight by equipment");
        app.SelectNode(5);
        Require(app.page == GuiApp::Order && app.selected == 1 && app.peer == 5, "Request draft");
        app.Open(GuiApp::Hidden);
        Require(!app.sim->Transport().results.GetLength() && app.sim->Now() == 0, "Cancel is passive");
        app.Pick(GuiApp::Tool::Connect);
        app.SelectNode(3);
        Require(app.page == GuiApp::Link && !app.sim->Net().Current().ContainsArc(1, 3), "One-way draft");
        app.Open(GuiApp::Launch);
        Require(app.preview.has_value(), "Launch preview");
        app.Open(GuiApp::Hidden);
        Require(!app.preview && app.sim->Net().Environment().Count() == Natural + 3, "Preview is isolated");
        mapview::View view{{220, 175}, {1e8, 5e7}, .002};
        ImVec2 p{345, 120};
        auto q = view.Project(view.Point(p));
        Require(std::abs(q.x - p.x) < .001 && std::abs(q.y - p.y) < .001, "Camera round trip");
        app.Pick(GuiApp::Tool::Request);
        app.SelectNode(Showcase::Ceres);
        GuiBenchmark::Frame(app);
        click(1000, 414); // Confirm in the actual request form.
        GuiBenchmark::Frame(app);
        Require(app.mission && app.sim->Transport().Lookup(app.mission).request.target == 16,
                "Ceres automatically photographs its own surface");
        Require(app.autoCamera && app.autoSpeed, "Automatic observation");
        app.running = true;
        app.speed = 1000000;
        for (int i = 0; i < 100 && !app.sim->Active(); ++i)
            GuiBenchmark::Frame(app);
        Require(app.sim->Active() && app.playback.Time() == 0, "Follow starts on TX");
        for (int i = 0; i < 400 && app.transition > 0; ++i)
            GuiBenchmark::Frame(app);
        Require(app.camera.span < 100000 && app.playback.Time() == 0, "Zoom before manual override");
        app.autoSpeed = false;
        for (int i = 0; i < 200 && !std::isfinite(app.sim->Transport().Lookup(app.mission).confirmed); ++i)
            GuiBenchmark::Frame(app);
        auto& r = app.sim->Transport().Lookup(app.mission);
        Require(std::isfinite(r.confirmed) && r.confirmed > r.delivered, "Follow reaches ACK");
        app.running = false;
        int returnFrames = 0;
        while (app.autoCamera && returnFrames < 400)
        {
            GuiBenchmark::Frame(app);
            ++returnFrames;
        }
        Require(returnFrames > 10 && !app.autoCamera && app.camera.network, "Smooth return to network view");
        auto file = app.sim->Net().Get(1).Find(r.version);
        Require(file && CameraImage(file->bytes) && !CameraImage(CameraHeader + "bad"), "Delivered PPM");
        app.config.startDay = 36525;
        app.Reset(GuiApp::Scene::Free);
        app.running = true;
        app.speed = 1000000;
        for (int i = 0; i < 12; ++i)
            GuiBenchmark::Frame(app);
        Require(app.running && app.playback.Time() > Day, "No limit on model days");
        app.config.startDay = 0;
    }
    static void Test()
    {
        Layers();
        GuiApp app;
        auto& io=ImGui::GetIO();
        for (auto size:{ImVec2{850,610},ImVec2{1370,848}})
        {
            io.DisplaySize=size;
            for (int page = 0; page <= GuiApp::AddSite; ++page)
            {
                app.Open(page);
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
        Observation(app);
        Interaction(app);
        Demo(app);
    }
};

int main(int argc, char** argv)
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
    if (argc==2 && std::string_view(argv[1])=="--benchmark") GuiBenchmark::Run();
    else GuiSmoke::Test();
    ImGui::DestroyContext();
    std::cout<<"GUI smoke tests passed\n";
}
