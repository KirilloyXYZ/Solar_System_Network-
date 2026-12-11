#include "GuiApp.hpp"
#include <fstream>

using namespace solar;
using namespace Theme;
namespace ui=ImGui;

void GuiApp::Decisions()
{
    auto& n=sim->net;
    Heading("Решения станции");
    PickStation("Станция",selected);
    auto& st=n.Get(selected);
    int strategy=int(sim->policy.strategy);
    if (ui::Combo("Стратегия",&strategy,Variants,4))
    {
        sim->policy.strategy=Strategy(strategy);
        pending=[this]{sim->Changed();};
    }
    if (strategy==3)
    {
        if (ui::InputDouble("Штраф, с",&sim->policy.alpha,60,600,"%.0f"))
            sim->policy.alpha=std::clamp(sim->policy.alpha,0.,1e7);
        ui::Checkbox("Риск только первого перехода",&sim->policy.firstOnly);
    }
    ui::Separator();
    Overline("ОЧЕРЕДЬ");
    if (!st.queue.GetLength()) Note("Очередь пуста");
    for (auto& j:st.queue)
        ui::Text("№%llu  %s   приор. %d    +%.0f с",(unsigned long long)j.request.id,
                 KindName(j.kind),j.request.priority,std::max(0.,j.wake-sim->now));
    ui::Separator();
    Overline("ПОСЛЕДНИЙ РАСЧЁТ");
    Note(st.decision.empty() ? "Планов пока нет" : st.decision.c_str());
    auto& choice=st.last;
    for (std::size_t i=0;i<choice.alternatives.GetLength();++i)
    {
        auto& p=choice.alternatives.Get(i);
        bool picked=int(i)==choice.selected;
        auto color=picked ? Green : p.rejection.empty() ? Text : Red;
        std::string route=std::to_string(p.hops.Get(0).from);
        for (auto& h:p.hops) route+=" > "+std::to_string(h.to);
        ui::TextColored(Tint(color),"%s  %s",picked ? "Выбран" : "План",route.c_str());
        ui::Text("T %.2f с    P %.3f%%    J %.2f",p.seconds,p.probability*100,p.score);
        if (!p.rejection.empty()) Note(p.rejection.c_str());
        ui::PushID(int(i));
        if (ui::TreeNode("Переходы"))
        {
            for (auto& h:p.hops)
            {
                ui::Text("%d > %d   %s",h.from,h.to,h.mode ? "Экономичный":"Быстрый");
                ui::Text("TX %.3f–%.3f с",h.tx.begin,h.tx.end);
                ui::Text("RX %.3f–%.3f с",h.rx.begin,h.rx.end);
                ui::Text("Готовность %.3f с",h.ready);
            }
            ui::TreePop();
        }
        ui::PopID();
        ui::Separator();
    }
}

void GuiApp::Comparison()
{
    Heading("Сравнение стратегий");
    Note("Земля запрашивает у Марса снимок и две телеметрии. Для каждого прогона сеть создаётся заново с настройками вкладки «Сценарий».");
    ui::Text("Среда %u    Ошибки %u",config.environment,config.errors);
    ui::Text("Штраф %.0f с    Ретрансляторы %s",sim->policy.alpha,config.relay ? "да" : "нет");
    if (experiment && !experiment->Done())
    {
        ui::ProgressBar(float(experiment->Progress()),{-1,14});
        if (ui::Button("Остановить сравнение")) experiment.reset();
    }
    else if (Primary("Выполнить шесть прогонов",{-1,0}))
    {
        running=false;
        pending=[this]{
            Config test=config;
            test.policy.alpha=sim->policy.alpha;
            experiment=std::make_unique<Experiment>(test);
        };
    }
    if (!experiment) return;
    if (experiment->Done() && ui::Button("Выгрузить CSV")) pending=[this]{
        if (auto path=ChooseBenchmarkCsv())
        {
            std::ofstream out(*path);
            experiment->Export(out);
            out.close();
            if (!out) throw std::runtime_error("Ошибка записи CSV");
        }
    };
    for (auto& r:experiment->rows)
    {
        ui::Separator();
        ui::TextColored(Tint(Blue),"%s",Variants[r.variant]);
        ui::Text("В срок %d из %d   ·   %.1f%%",r.onTime,r.total,r.Success());
        ui::ProgressBar(float(r.Success()/100),{-1,6},"");
        if (std::isfinite(r.Mean())) ui::Text("Среднее время %.1f с",r.Mean());
        ui::Text("Ожидание %.1f с    %.1f Дж",r.wait,r.energy);
        ui::Text("%zu Б   /   %d повторов   /   %d сбоев",r.useful,r.retries,r.failures);
        ui::Text("Опоздали %d    Истекли %d",r.late,r.expired);
    }
}

void GuiApp::Setup()
{
    Heading("Новый сценарий");
    Note("Эфемериды охватывают 2027 год. Начало сценария задаётся с 1 января по 30 декабря.");
    ui::InputText("Дата",date,sizeof(date));
    ui::InputScalar("Среда",ImGuiDataType_U32,&config.environment);
    ui::InputScalar("Ошибки",ImGuiDataType_U32,&config.errors);
    if (ui::InputDouble("Частота, x",&config.rate,.1,1,"%.2f"))
        config.rate=std::clamp(config.rate,0.,30.);
    if (ui::InputDouble("Батарея, x",&config.battery,.1,1,"%.3f"))
        config.battery=std::clamp(config.battery,.001,20.);
    ui::Checkbox("Два ретранслятора",&config.relay);
    Note("Сравнение использует эти параметры и начальную конфигурацию Земля–Марс. Изменения текущей сети в прогоны не переносятся.");
    if (Primary("Начать заново")) ui::OpenPopup("Новый сценарий");
    if (ui::BeginPopup("Новый сценарий"))
    {
        ui::TextUnformatted("Текущие задания и файлы будут сброшены.");
        if (ui::Button("Создать")) { pending=[this]{Reset();}; ui::CloseCurrentPopup(); }
        ui::SameLine();
        if (ui::Button("Отмена")) ui::CloseCurrentPopup();
        ui::EndPopup();
    }
    ui::Separator();
    Overline("ТЕКУЩАЯ СЕТЬ");
    auto& s=*sim;
    ui::Text("%zu вершин     %zu дуг",s.net.graph.GetVertexCount(),s.net.graph.GetArcCount());
    ui::Text("Время %.2f с     Версия %llu",s.now,(unsigned long long)s.net.graph.GetVersion());
    auto& m=s.protocol.metrics;
    ui::Text("Передано %zu Б    Принято %zu Б",m.emitted,m.received);
    ui::Text("Срывы %d    Повторы %d",m.errors,m.retries);
    ui::Text("Расход на операции %.1f Дж",m.joules);
}
