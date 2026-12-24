#include "GuiApp.hpp"
#include <fstream>

using namespace solar;
using namespace Theme;
namespace ui=ImGui;

void GuiApp::Decisions()
{
    auto& n=sim->Net();
    Heading("Решения станции");
    if (PickStation("Станция", selected)) highlight = true;
    auto& st=n.Get(selected);
    auto policy=sim->GetPolicy();
    bool changed=false;
    if (ui::BeginCombo("Стратегия",StrategyById(policy.strategy).name)){
        for(const auto& option:Strategies()) if(ui::Selectable(option.name,policy.strategy==option.id)){
            policy.strategy=option.id;
            changed=true;
        }
        ui::EndCombo();
    }
    if(StrategyById(policy.strategy).usesRisk){
        if (ui::InputDouble("Штраф, с",&policy.alpha,60,600,"%.0f")){
            policy.alpha=std::clamp(policy.alpha,0.,1e7);
            changed=true;
        }
        changed|=ui::Checkbox("Риск только первого перехода",&policy.firstOnly);
    }
    if(changed) pending=[this,policy]{sim->SetPolicy(policy);};
    ui::Separator();
    Overline("ОЧЕРЕДЬ");
    if (!st.queue.GetLength()) Note("Очередь пуста");
    for (auto& j:st.queue)
        ui::Text("№%llu  %s   приор. %d    +%.0f с",(unsigned long long)j.request.id,
                 KindName(j.kind),j.request.priority,std::max(0.,j.wake-playback.Time()));
    ui::Separator();
    Overline("ПОСЛЕДНИЙ РАСЧЁТ");
    Note(st.decision.empty() ? "Планов пока нет" : st.decision.c_str());
    auto& choice=st.last;
    if(choice.truncated) Note("Бюджет поиска исчерпан. Рассмотрена часть вариантов.");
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
                ui::Text("%d > %d   %s",h.from,h.to,n.GetMode(h.mode).name.c_str());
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
    if (!experiment || experiment->Done())
    {
        if (ui::Button("Отказ ретранслятора", {-1, 0})) ui::OpenPopup("Запуск демо");
        if (ui::BeginPopup("Запуск демо"))
        {
            ui::TextUnformatted("Сбросить сеть для опыта с шестью станциями?");
            ui::TextUnformatted("После излучения команды откажет ретранслятор №2.");
            if (Primary("Запустить"))
            {
                pendingUi = [this] { StartFailure(); };
                ui::CloseCurrentPopup();
            }
            ui::SameLine();
            if (ui::Button("Отмена")) ui::CloseCurrentPopup();
            ui::EndPopup();
        }
        ui::Separator();
    }
    Heading("Сравнение стратегий");
    ui::Combo("Эксперимент",&trialScenario,TrialNames,int(std::size(TrialNames)));
    ui::Text("Среда %u    Ошибки %u",config.environment,config.errors);
    ui::Text("Штраф %.0f с    Ретрансляторы %s",sim->GetPolicy().alpha,(trialScenario!=int(TrialScenario::EarthMars) || config.relay) ? "да" : "нет");
    if (experiment && !experiment->Done())
    {
        ui::ProgressBar(float(experiment->Progress()),{-1,14});
        if (ui::Button("Остановить сравнение")) experiment.reset();
    }
    else if (Primary("Сравнить стратегии",{-1,0}))
    {
        running=false;
        pendingUi=[this]{
            Config test=config;
            test.policy.alpha=sim->GetPolicy().alpha;
            experiment=std::make_unique<Experiment>(test,TrialScenario(trialScenario));
        };
    }
    if (!experiment) return;
    if (experiment->Done() && ui::Button("Выгрузить CSV")) pendingUi=[this]{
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
        ui::TextColored(Tint(Blue),"%s",experiment->VariantName(r.variant).c_str());
        ui::Text("В срок %d из %d   ·   %.1f%%",r.onTime,r.total,r.Success());
        ui::ProgressBar(float(r.Success()/100),{-1,6},"");
        if (std::isfinite(r.Mean())) ui::Text("Среднее время %.1f с",r.Mean());
        ui::Text("Ожидание %.1f с    %.1f Дж",r.wait,r.energy);
        ui::Text("%zu Б   /   %d повторов   /   %d сбоев",r.useful,r.retries,r.failures);
        ui::Text("Отказы %d    Лимит поиска %d",r.refused,r.limited);
        ui::Text("Опоздали %d    Истекли %d",r.late,r.expired);
    }
}

void GuiApp::Setup()
{
    Heading("Новый сценарий");
    ui::Combo("Сеть", &nextScene, "Демонстрация\0Свободный\0");
    Note(nextScene == 0
             ? "Восемь станций. Старт с нулевых суток. Движение продолжается без ограничения по дате."
             : "Один центр на Земле. Добавляйте узлы в разделе «Станции» и дуги в разделе «Каналы».");
    if (experiment && !experiment->Done()) Note("Сначала остановите сравнение.");
    ui::BeginDisabled(experiment && !experiment->Done());
    if (nextScene || ui::CollapsingHeader("Параметры сравнения"))
    {
        ui::InputScalar("Стартовые сутки", ImGuiDataType_U32, &config.startDay);
        ui::InputScalar("Среда", ImGuiDataType_U32, &config.environment);
        ui::InputScalar("Ошибки", ImGuiDataType_U32, &config.errors);
        if (ui::InputDouble("Частота, x", &config.rate, .1, 1, "%.2f"))
            config.rate = std::clamp(config.rate, 0., 30.);
        if (ui::InputDouble("Батарея, x", &config.battery, .1, 1, "%.3f"))
            config.battery = std::clamp(config.battery, .001, 20.);
        ui::Checkbox("Два ретранслятора для сравнения", &config.relay);
        Note("Сравнение начинает каждый прогон с выбранного сценария. В двух сценариях с альтернативными "
             "маршрутами участвуют оба ретранслятора.");
    }
    if (Primary("Начать заново")) ui::OpenPopup("Новый сценарий");
    if (ui::BeginPopup("Новый сценарий"))
    {
        ui::TextUnformatted("Текущие задания и файлы будут сброшены.");
        if (ui::Button("Создать"))
        {
            pendingUi = [this] { Reset(nextScene ? Scene::Free : Scene::Demo); };
            ui::CloseCurrentPopup();
        }
        if (!nextScene)
        {
            ui::SameLine();
            if (ui::Button("Создать на паузе"))
            {
                pendingUi = [this]
                {
                    Reset();
                    running = false;
                };
                ui::CloseCurrentPopup();
            }
        }
        ui::SameLine();
        if (ui::Button("Отмена")) ui::CloseCurrentPopup();
        ui::EndPopup();
    }
    ui::Separator();
    ui::EndDisabled();
    Overline("ТЕКУЩАЯ СЕТЬ");
    auto& s=*sim;
    ui::Text("%zu вершин     %zu дуг",s.Net().Current().GetVertexCount(),s.Net().Current().GetArcCount());
    ui::Text("Время %.2f с     Версия %llu",playback.Time(),(unsigned long long)s.Net().Current().GetVersion());
    auto& m=s.Transport().metrics;
    ui::Text("Передано %zu Б    Принято %zu Б",m.emitted,m.received);
    ui::Text("Срывы %d    Повторы %d",m.errors,m.retries);
    ui::Text("Расход на операции %.1f Дж",m.joules);
}
