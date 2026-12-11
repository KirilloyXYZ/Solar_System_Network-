#include "GuiApp.hpp"
#include <fstream>
#include <sstream>
#include <limits>

using namespace solar;
using namespace Theme;
namespace ui=ImGui;

static bool Number(const char* label,double& v,double lo,double hi,double step=1)
{
    if (!ui::InputDouble(label,&v,step,step*10,"%.4g")) return false;
    v=std::isfinite(v) ? std::clamp(v,lo,hi) : lo;
    return true;
}

static void Output(const File& f)
{
    if (auto path=ExportPath(f.name))
    {
        std::ofstream out(*path,std::ios::binary);
        out.write(f.bytes.data(),std::streamsize(f.bytes.size()));
        out.close();
        if (!out) throw std::runtime_error("Не удалось сохранить файл");
    }
}

void GuiApp::Jobs()
{
    auto& n=sim->net;
    Heading("Научный обмен");
    PickStation("Инициатор",selected);
    PickStation("Исполнитель",peer);
    auto& s=n.Get(selected);
    auto& remote=n.Get(peer);
    ui::Combo("Действие",&kind,"Снимок\0Телеметрия\0Запрос файла\0");
    if (!kind) PickBody("Цель съёмки",target);
    ui::SliderInt("Приоритет",&priority,0,10);
    ui::SliderInt("Срок, ч",&deadline,0,96);
    ui::SliderInt("Хранение, ч",&lifetime,1,168);
    if (!deadline) Note("Без срока доставки");
    if (deadline>lifetime) Note("Срок хранения закончится раньше срока доставки.");
    auto submit=[&](Id version){
        Request r;
        r.client=selected; r.worker=peer; r.priority=priority; r.target=target;
        r.file=version; r.science=Kind(kind);
        if (deadline) r.deadline=sim->now+deadline*3600.;
        r.expires=sim->now+lifetime*3600.;
        pending=[this,r]{sim->Submit(r);};
    };
    if (kind<2)
    {
        ui::BeginDisabled(!remote.science);
        if (Primary("Поставить задание",{-1,0})) submit(0);
        ui::EndDisabled();
        if (!remote.science) Note("У исполнителя нет научного прибора.");
    }
    else
    {
        Note("Доступные версии у исполнителя");
        if (!remote.files.GetLength()) Note("Файлов пока нет");
        for (auto& f:remote.files)
        {
            ui::PushID(int(f.id));
            if (ui::Button("Запросить")) submit(f.id);
            ui::SameLine(); ui::Text("%s  ·  %zu Б",f.name.c_str(),f.bytes.size());
            ui::PopID();
        }
    }
    ui::Separator();
    Overline("ЗАДАНИЯ СЕТИ");
    if (!sim->protocol.results.GetLength()) Note("Выберите действие и нажмите «Поставить задание», затем «Пуск».");
    for (auto i=sim->protocol.results.GetLength();i>0;--i)
    {
        auto& r=sim->protocol.results.Get(i-1);
        bool ok=std::isfinite(r.delivered);
        bool late=ok && r.delivered>r.request.deadline;
        const char* status=ok ? (late ? "Опоздание":"Проверено") : r.expired ? "Срок хранения истёк" :
                           sim->now>r.request.deadline ? "Срок пропущен" :
                           std::isfinite(r.executed) ? "Доставка" : "В очереди";
        ui::TextColored(Tint(ok && !late ? Green : late || r.expired ? Red : Muted),
                        "№%llu   %s   /   %s",(unsigned long long)r.request.id,KindName(r.request.science),status);
        if (ok) ui::Text("%.1f с    %zu Б",r.delivered-r.request.created,r.bytes);
        else if (n.graph.ContainsVertex(r.request.client)) for (auto& a:n.Get(r.request.client).inbox)
            if (a.request.id==r.request.id && a.received.GetLength())
                ui::ProgressBar(float(a.count)/a.received.GetLength(),{-1,10});
    }
    ui::Separator();
    Overline("ФАЙЛЫ ИНИЦИАТОРА");
    ui::Text("%zu / %zu КиБ",s.Used()/1024,s.memory/1024);
    if (ui::Button("Импортировать файл")) pending=[this]{
        if (auto path=ImportPath())
        {
            auto& st=sim->net.Get(selected);
            auto size=std::filesystem::file_size(*path);
            if (size>st.Free() || size>UINT32_MAX) throw std::runtime_error("Не хватает места для файла");
            std::string data(std::size_t(size),'\0');
            std::ifstream file(*path,std::ios::binary);
            if (!file.read(data.data(),std::streamsize(size))) throw std::runtime_error("Ошибка чтения");
            sim->protocol.Import(st,path->filename().string(),std::move(data));
        }
    };
    for (auto& f:s.files)
    {
        ui::PushID(int(f.id));
        ui::TextWrapped("%s  ·  %zu Б",f.name.c_str(),f.bytes.size());
        if (ui::IsItemHovered()) ui::SetTooltip("SHA-256\n%s",f.hash.c_str());
        if (ui::SmallButton("Сохранить")) pending=[this,id=f.id]{Output(*sim->net.Get(selected).Find(id));};
        if (selected!=peer)
        {
            ui::SameLine();
            if (ui::SmallButton("Отправить исполнителю")) pending=[this,id=f.id]{
                sim->SendFile(selected,peer,id,lifetime*3600.,priority,deadline ? sim->now+deadline*3600. : INFINITY);
            };
        }
        ui::PopID();
    }
}

void GuiApp::Stations()
{
    auto& n=sim->net;
    Heading("Станции");
    PickStation("Станция",selected);
    auto& s=n.Get(selected);
    ui::Text("%s   /   №%d",n.world.Name(s.site.body).c_str(),s.id);
    ui::ProgressBar(float(s.charge/s.capacity),{-1,14});
    ui::Text("Заряд %.1f кДж    Выработка %.1f Вт",s.charge/1000,n.Generation(s.id,sim->now));
    ui::Text("Свободно %zu КиБ    Заданий %zu",s.Free()/1024,s.queue.GetLength());
    ui::BeginDisabled(bool(sim->active));
    bool edited=ui::Checkbox("Включена",&s.enabled);
    ui::SameLine(); edited|=ui::Checkbox("Ретрансляция",&s.relay);
    edited|=ui::Checkbox("Научные приборы",&s.science);
    if (ui::CollapsingHeader("Питание и память"))
    {
        edited|=Number("Ёмкость, Дж",s.capacity,1,1e9,1000);
        s.charge=std::min(s.charge,s.capacity);
        edited|=Number("Заряд, Дж",s.charge,0,s.capacity,1000);
        edited|=Number("Предел, Вт",s.peak,0,1e6,10);
        edited|=Number("Нагрузка, Вт",s.base,0,1e5);
        edited|=Number("Источник, Вт",s.independent,0,1e5);
        edited|=Number("Панели, м²",s.area,0,1e4,.1);
        edited|=Number("КПД",s.efficiency,0,1,.01);
        int kb=int(s.memory/1024);
        if (ui::InputInt("Память, КиБ",&kb))
        {
            s.memory=std::max(s.Used(),std::size_t(std::clamp(kb,1,1048576))*1024);
            edited=true;
        }
    }
    if (ui::CollapsingHeader("Терминал"))
    {
        edited|=Number("Усиление, дБ",s.gain,0,120);
        edited|=Number("Шум, К",s.noiseK,1,10000);
        for (int i=0;i<2;++i)
        {
            bool band=s.bands&(1<<i);
            if (ui::Checkbox(i ? "Экономичный" : "Быстрый",&band)) { s.bands^=1<<i; edited=true; }
        }
    }
    if (ui::CollapsingHeader("Автономные задания"))
    {
        PickStation("Адресат",s.reportTo);
        if (Number("Период, с",s.every,0,Day,60))
            s.next=s.every>0 ? sim->now+s.every : INFINITY;
        Number("Порог заряда",s.threshold,0,1,.05);
        ui::Checkbox("Снимать при появлении цели",&s.observe);
        if (s.observe) PickBody("Цель",s.watch);
        Note("Нулевой период или порог отключает соответствующее условие.");
    }
    if (edited) pending=[this]{sim->Changed();};
    if (n.stations.GetLength()>1 && ui::Button("Удалить станцию")) ui::OpenPopup("Удаление");
    if (ui::BeginPopup("Удаление"))
    {
        ui::TextUnformatted("Станция потеряет свою очередь и файлы.");
        if (ui::Button("Подтвердить"))
        {
            pending=[this]{sim->net.Remove(selected); sim->Changed();};
            ui::CloseCurrentPopup();
        }
        ui::EndPopup();
    }
    ui::Separator();
    Overline("НОВАЯ СТАНЦИЯ");
    ui::InputText("Название",stationName,sizeof(stationName));
    PickBody("Объект",newSite.body);
    if (newSite.body<Natural)
    {
        Number("Долгота",newSite.longitude,-180,180);
        Number("Широта",newSite.latitude,-90,90);
    }
    if (Primary("Разместить")) pending=[this]{
        if (!sim->net.world.Exists(newSite.body,sim->now)) throw std::runtime_error("Объект недоступен");
        selected=sim->net.Add(stationName,newSite);
        sim->Changed();
    };
    ui::EndDisabled();
    if (sim->active) Note("Сеть можно редактировать между операциями.");
}

void GuiApp::Channels()
{
    auto& n=sim->net;
    Heading("Направленная связь");
    PickStation("Откуда",selected);
    PickStation("Куда",peer);
    if (selected==peer) { Note("Выберите две разные станции."); return; }
    if (ui::Button("Поменять направление")) std::swap(selected,peer);
    auto a=selected,b=peer;
    double d=(n.world.Position(n.Get(a).site,sim->now)-n.world.Position(n.Get(b).site,sim->now)).Length();
    ui::Text("%.0f км     %.3f с в одну сторону",d,d/C);
    bool exists=n.graph.ContainsArc(a,b);
    bool enabled=exists && n.graph.GetArcData(a,b).enabled;
    ui::BeginDisabled(bool(sim->active));
    if (ui::Button(enabled ? "Отключить" : exists ? "Включить" : "Создать канал"))
        pending=[this,a,b,enabled]{sim->net.Connect(a,b,!enabled); sim->Changed();};
    if (exists)
    {
        ui::SameLine();
        if (ui::Button("Удалить дугу")) pending=[this,a,b]{sim->net.graph.RemoveArc(a,b); sim->Changed();};
    }
    ui::EndDisabled();
    if (enabled)
    {
        ui::Separator();
        Overline("ОКНА ОТ НАЧАЛА СЦЕНАРИЯ");
        for (int i=0;i<2;++i)
        {
            auto radio=n.Link(a,b,i,sim->now);
            ui::TextColored(Tint(radio.usable ? Green : Muted),"%s    %s",i ? "Экономичный" : "Быстрый",
                            radio.usable ? "Доступен" : "Закрыт");
            if (radio.usable) ui::Text("Вероятность ошибки бита %.2g",radio.ber);
            int count=0;
            for (auto& w:n.graph.GetArcData(a,b).contacts)
                if (w.mode==i && w.time.end>sim->now && count++<4)
                    ui::Text("  %.3f – %.3f ч",w.time.begin/3600,w.time.end/3600);
            if (!count) Note("Нет окон на текущем горизонте");
        }
    }
    ui::Separator();
    Overline("РАДИОРЕЖИМЫ СЕТИ");
    ui::BeginDisabled(bool(sim->active));
    ui::Combo("Режим",&mode,"Быстрый\0Экономичный\0");
    auto& m=n.modes[mode];
    bool edit=Number("Бит/с",m.rate,1,1e10,1000);
    edit|=Number("Частота, Гц",m.frequency,1e6,1e12,1e6);
    edit|=Number("Полоса, Гц",m.bandwidth,1,1e10,1000);
    edit|=Number("Излучение, Вт",m.watts,.01,1e6);
    edit|=Number("Передача, Вт",m.transmit,m.watts,1e6);
    m.transmit=std::max(m.transmit,m.watts);
    edit|=Number("Приём, Вт",m.receive,.01,1e5);
    edit|=Number("Предел BER",m.maxBer,0,.1,1e-7);
    if (edit) pending=[this]{sim->Changed();};
    ui::EndDisabled();
}

void GuiApp::Environment()
{
    auto& n=sim->net;
    Heading("Среда и события");
    bool change=ui::Checkbox("Автоматические события",&sim->automatic);
    ui::Combo("Воздействие",&source,"Буря\0Помеха\0Отказ терминала\0Сбой питания\0");
    auto& z=n.sources[source];
    PickStation("Область",z.target,true);
    if (z.target) Number("Радиус, км",z.radius,0,1e10,1000);
    change|=Number("В сутки",z.perDay,0,100,.1);
    Number("Длительность, с",z.duration,.1,Day,30);
    Number("Сила",z.strength,0,10,.1);
    if (source==1)
    {
        int band=z.band+1;
        if (ui::Combo("Диапазон",&band,"Оба\0Быстрый\0Экономичный\0")) z.band=band-1;
    }
    if (change) sim->RatesChanged();
    ui::SliderInt("Интервал, ч",&interval,1,168);
    ui::Text("Вероятность за %d ч    %.2f%%",interval,sim->automatic ? 100*z.Probability(interval*3600.) : 0.);
    if (Primary("Запустить вручную")) pending=[this,z]{sim->Trigger(z);};
    ui::Separator();
    Overline("ЗАПУСК ОБЪЕКТА");
    ui::InputText("Имя",objectName,sizeof(objectName));
    ui::Checkbox("Астероид",&asteroid);
    PickBody("Относительно",body);
    Number("Радиус тела, км",radius,.001,1e5,.1);
    double xyz[]={offset.x,offset.y,offset.z},v[]={velocity.x,velocity.y,velocity.z};
    if (ui::InputScalarN("X Y Z, км",ImGuiDataType_Double,xyz,3,nullptr,nullptr,"%.5g"))
        offset={xyz[0],xyz[1],xyz[2]};
    if (ui::InputScalarN("V, км/с",ImGuiDataType_Double,v,3,nullptr,nullptr,"%.5g"))
        velocity={v[0],v[1],v[2]};
    if (ui::Button("Добавить объект")) pending=[this]{
        auto& world=sim->net.world;
        auto st=world.At(body,sim->now);
        st.p=st.p+offset; st.v=st.v+velocity;
        newSite.body=world.Launch(objectName,st,radius,sim->now,asteroid);
        focus=body; pan={}; scale=1;
        sim->Changed();
    };
    for (int i=Natural;i<n.world.Count();++i)
        ui::Text("%s   %s",n.world.Name(i).c_str(),n.world.Exists(i,sim->now) ? "В полёте":"Столкновение");
}
