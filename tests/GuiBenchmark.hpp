#pragma once
#include "../gui/GuiApp.hpp"
#include <chrono>
#include <iostream>

struct GuiBenchmark
{
    using Clock = std::chrono::steady_clock;
    static double Ms(Clock::time_point start)
    {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }

    static double Frame(GuiApp& app)
    {
        auto start = Clock::now();
        app.Poll();
        ImGui::NewFrame();
        app.Draw();
        ImGui::Render();
        if (!app.error.empty()) throw std::runtime_error(app.error);
        return Ms(start);
    }

    static void Run()
    {
        auto& io = ImGui::GetIO();
        io.DisplaySize = {1370, 848};
        io.DeltaTime = 1.f / 60;
        std::cout << std::unitbuf;
        GuiApp app;
        for (auto scene : {GuiApp::Scene::Free, GuiApp::Scene::Demo})
        {
            app.Reset(scene);
            app.speed = 1000000;
            app.running = true;
            double frames[120];
            for (double& frame : frames)
                frame = Frame(app);
            std::sort(std::begin(frames), std::end(frames));
            std::cout << "speed " << app.sim->Net().Stations().GetLength() << " stations x "
                      << app.playback.Time() / 2 << " p50 " << frames[59] << " p95 " << frames[113] << " p99 "
                      << frames[118] << " max " << frames[119] << "\n";
            double paused = app.playback.Time();
            app.running = false;
            Frame(app);
            if (app.playback.Time() != paused) throw std::runtime_error("Paused frame advanced");
        }
        app.config.rate = 0;
        app.page = 1;
        for (int count : {4, 6, 8, 10})
        {
            app.Reset(GuiApp::Scene::Benchmark);
            auto& net = app.sim->EditNetwork();
            auto add = [&](int i) { return net.Add("Site " + std::to_string(i), {3, 15. * i}); };
            for (int i = 5; i < count; ++i)
                add(i);
            Frame(app);
            if (count > 4)
            {
                double insert = 0;
                app.pending = [&]
                {
                    auto begin = Clock::now();
                    app.selected = add(count);
                    insert = Ms(begin);
                };
                auto frame = Frame(app);
                std::cout << "add " << count << " insert_ms " << insert << " frame_ms " << frame << "\n";
            }
            // Warm both versions before measuring the same two 72-frame sequences.
            auto begin = Clock::now();
            net.Refresh(0);
            std::cout << "refresh " << count << " ms " << Ms(begin) << "\n";
            app.running = true;
            for (float speed : {600.f, 50000.f})
            {
                app.speed = speed;
                double frames[72], previous = app.playback.Time(), jump = 0;
                int moves = 0;
                for (double& ms : frames)
                {
                    ms = Frame(app);
                    double t = app.playback.Time();
                    if (t != previous) ++moves;
                    jump = std::max(jump, t - previous);
                    previous = t;
                }
                std::sort(std::begin(frames), std::end(frames));
                std::cout << "run " << count << " x " << speed << " median " << frames[36] << " p95 "
                          << frames[68] << " max " << frames[71] << " moves " << moves << " jump " << jump
                          << " t " << previous << "\n";
            }
        }
        app.page = 0;
        app.config.rate = 1;
        for (int count : {10, 24})
        {
            app.Reset(GuiApp::Scene::Benchmark);
            auto& net = app.sim->EditNetwork();
            for (int i = 5; i < count; ++i)
                net.Add("S", {3, 15. * i});
            Frame(app);
            app.pending = [&] { app.selected = net.Add("S", {3, 15. * count}); };
            std::cout << "add " << count << " " << Frame(app) << "\n";
            app.speed = 50000;
            app.running = true;
            solar::Request r;
            r.client = 1;
            r.worker = 2;
            auto id = app.sim->Submit(r);
            int frames = 0, slow = 0;
            double max = 0, total = 0;
            while (frames < 2000 && app.sim->Now() < 65000)
            {
                double dt = Frame(app);
                if (dt > 16.67)
                {
                    ++slow;
                    std::cout << "slow " << frames << " " << dt << " t " << app.sim->Now() << "\n";
                }
                total += dt;
                ++frames;
                max = std::max(max, dt);
            }
            if (!std::isfinite(app.sim->Transport().Lookup(id).delivered) || app.sim->Now() < 65000)
                throw std::runtime_error("Incomplete telemetry benchmark");
            std::cout << count << " nframes " << frames << " slow " << slow << " max " << max << " total "
                      << total << " delivered " << app.sim->Transport().Lookup(id).delivered << "\n";
        }
    }
};
