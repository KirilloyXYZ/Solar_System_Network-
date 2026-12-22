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
    auto& n=sim->Net();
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
        if (deadline) r.deadline=sim->Now()+deadline*3600.;
        r.expires=sim->Now()+lifetime*3600.;
        pending=[this,r]{sim->Submit(r);};
    };
    if (kind<2)
    {
        ui::BeginDisabled(!remote.settings.science);
        if (Primary("Поставить задание",{-1,0})) submit(0);
        ui::EndDisabled();
        if (!remote.settings.science) Note("У исполнителя нет научного прибора.");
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
    if (!sim->Transport().results.GetLength()) Note("Выберите действие и нажмите «Поставить задание», затем «Пуск».");
    for (auto i=sim->Transport().results.GetLength();i>0;--i)
    {
        auto& r=sim->Transport().results.Get(i-1);
        bool ok=std::isfinite(r.delivered);
        bool late=ok && r.delivered>r.request.deadline;
        const char* status=ok ? (late ? "Опоздание":"Проверено") : r.expired ? "Срок хранения истёк" :
                           sim->Now()>r.request.deadline ? "Срок пропущен" :
                           std::isfinite(r.executed) ? "Доставка" : "В очереди";
        ui::TextColored(Tint(ok && !late ? Green : late || r.expired ? Red : Muted),
                        "№%llu   %s   /   %s",(unsigned long long)r.request.id,KindName(r.request.science),status);
        if (ok) ui::Text("%.1f с    %zu Б",r.delivered-r.request.created,r.bytes);
        else if (n.Topology().ContainsVertex(r.request.client)) for (auto& a:n.Get(r.request.client).inbox)
            if (a.request.id==r.request.id && a.received.GetLength())
                ui::ProgressBar(float(a.count)/a.received.GetLength(),{-1,10});
    }
    ui::Separator();
    Overline("ФАЙЛЫ ИНИЦИАТОРА");
    ui::Text("%zu / %zu КиБ",s.Used()/1024,s.settings.memory/1024);
    if (ui::Button("Импортировать файл")) pending=[this]{
        if (auto path=ImportPath())
        {
            auto& st=sim->Net().Get(selected);
            auto size=std::filesystem::file_size(*path);
            if (size>st.Free() || size>UINT32_MAX) throw std::runtime_error("Не хватает места для файла");
            std::string data(std::size_t(size),'\0');
            std::ifstream file(*path,std::ios::binary);
            if (!file.read(data.data(),std::streamsize(size))) throw std::runtime_error("Ошибка чтения");
            sim->ImportFile(selected,path->filename().string(),std::move(data));
        }
    };
    for (auto& f:s.files)
    {
        ui::PushID(int(f.id));
        ui::TextWrapped("%s  ·  %zu Б",f.name.c_str(),f.bytes.size());
        if (ui::IsItemHovered()) ui::SetTooltip("SHA-256\n%s",f.hash.c_str());
        if (ui::SmallButton("Сохранить")) pending=[this,id=f.id]{Output(*sim->Net().Get(selected).Find(id));};
        if (selected!=peer)
        {
            ui::SameLine();
            if (ui::SmallButton("Отправить исполнителю")) pending=[this,id=f.id]{
                sim->SendFile(selected,peer,id,lifetime*3600.,priority,deadline ? sim->Now()+deadline*3600. : INFINITY);
            };
        }
        ui::PopID();
    }
}

void GuiApp::Stations()
{
    auto& n=sim->Net();
    Heading("Станции");
    PickStation("Станция",selected);
    auto& s=n.Get(selected);
    ui::Text("%s   /   №%d",n.Environment().Name(s.site.body).c_str(),s.id);
    ui::ProgressBar(float(s.state.charge/s.settings.capacity),{-1,14});
    ui::Text("Заряд %.1f кДж    Выработка %.1f Вт",s.state.charge/1000,n.Generation(s.id,sim->Now()));
    ui::Text("Свободно %zu КиБ    Заданий %zu",s.Free()/1024,s.queue.GetLength());
    ui::BeginDisabled(bool(sim->Active()));
    StationSettings settings=s.settings;
    double charge=s.state.charge;
    bool edited=ui::Checkbox("Включена",&settings.enabled);
    ui::SameLine(); edited|=ui::Checkbox("Ретрансляция",&settings.relay);
    edited|=ui::Checkbox("Научные приборы",&settings.science);
    if (ui::CollapsingHeader("Питание и память"))
    {
        edited|=Number("Ёмкость, Дж",settings.capacity,1,1e9,1000);
        charge=std::min(charge,settings.capacity);
        edited|=Number("Заряд, Дж",charge,0,settings.capacity,1000);
        edited|=Number("Предел, Вт",settings.peak,0,1e6,10);
        edited|=Number("Нагрузка, Вт",settings.base,0,1e5);
        edited|=Number("Источник, Вт",settings.independent,0,1e5);
        edited|=Number("Панели, м²",settings.area,0,1e4,.1);
        edited|=Number("КПД",settings.efficiency,0,1,.01);
        int kb=int(settings.memory/1024);
        if (ui::InputInt("Память, КиБ",&kb))
        {
            settings.memory=std::max(s.Used(),std::size_t(std::clamp(kb,1,1048576))*1024);
            edited=true;
        }
    }
    if (ui::CollapsingHeader("Терминал"))
    {
        edited|=Number("Усиление, дБ",settings.gain,0,120);
        edited|=Number("Шум, К",settings.noiseK,1,10000);
        for (int i=0;i<n.ModeCount();++i)
        {
            bool band=settings.Supports(i);
            if (ui::Checkbox(n.GetMode(i).name.c_str(),&band))
            {
                while (settings.bands.GetLength()<=std::size_t(i)) settings.bands.Append(false);
                settings.bands.Get(i)=band;
                edited=true;
            }
        }
    }
    if (ui::CollapsingHeader("Автономные задания"))
    {
        auto oldTarget=settings.reportTo;
        PickStation("Адресат",settings.reportTo);
        edited|=oldTarget!=settings.reportTo;
        edited|=Number("Период, с",settings.every,0,Day,60);
        edited|=Number("Порог заряда",settings.threshold,0,1,.05);
        edited|=ui::Checkbox("Снимать при появлении цели",&settings.observe);
        if (settings.observe) { auto old=settings.watch; PickBody("Цель",settings.watch); edited|=old!=settings.watch; }
        Note("Нулевой период или порог отключает соответствующее условие.");
    }
    if (edited) pending=[this,id=selected,settings,charge]{sim->EditNetwork().ConfigureStation(id,settings,charge);};
    if (n.Stations().GetLength()>1 && ui::Button("Удалить станцию")) ui::OpenPopup("Удаление");
    if (ui::BeginPopup("Удаление"))
    {
        ui::TextUnformatted("Станция потеряет свою очередь и файлы.");
        if (ui::Button("Подтвердить"))
        {
            pending=[this]{sim->EditNetwork().Remove(selected);};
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
        if (!sim->Net().Environment().Exists(newSite.body,sim->Now())) throw std::runtime_error("Объект недоступен");
        selected=sim->EditNetwork().Add(stationName,newSite);
    };
    ui::EndDisabled();
    if (sim->Active()) Note("Сеть можно редактировать между операциями.");
}

void GuiApp::Channels()
{
    auto& n=sim->Net();
    Heading("Направленная связь");
    PickStation("Откуда",selected);
    PickStation("Куда",peer);
    if (selected==peer) { Note("Выберите две разные станции."); return; }
    if (ui::Button("Поменять направление")) std::swap(selected,peer);
    auto a=selected,b=peer;
    double d=(n.Environment().Position(n.Get(a).site,sim->Now())-n.Environment().Position(n.Get(b).site,sim->Now())).Length();
    ui::Text("%.0f км     %.3f с в одну сторону",d,d/C);
    bool exists=n.Topology().ContainsArc(a,b);
    bool enabled=exists && n.Topology().GetArcData(a,b).enabled;
    ui::BeginDisabled(bool(sim->Active()));
    if (ui::Button(enabled ? "Отключить" : exists ? "Включить" : "Создать канал"))
        pending=[this,a,b,enabled]{sim->EditNetwork().Connect(a,b,!enabled);};
    if (exists)
    {
        ui::SameLine();
        if (ui::Button("Удалить дугу")) pending=[this,a,b]{sim->EditNetwork().Disconnect(a,b);};
    }
    ui::EndDisabled();
    if (enabled)
    {
        ui::Separator();
        Overline("ОКНА ОТ НАЧАЛА СЦЕНАРИЯ");
        for (int i=0;i<n.ModeCount();++i)
        {
            auto radio=n.Link(a,b,i,sim->Now());
            ui::TextColored(Tint(radio.usable ? Green : Muted),"%s    %s",n.GetMode(i).name.c_str(),
                            radio.usable ? "Доступен" : "Закрыт");
            if (radio.usable) ui::Text("Вероятность ошибки бита %.2g",radio.ber);
            int count=0;
            for (auto& w:n.Topology().GetArcData(a,b).contacts)
                if (w.mode==i && w.time.end>sim->Now() && count++<4)
                    ui::Text("  %.3f – %.3f ч",w.time.begin/3600,w.time.end/3600);
            if (!count) Note("Нет окон на текущем горизонте");
        }
    }
    ui::Separator();
    Overline("РАДИОРЕЖИМЫ СЕТИ");
    ui::BeginDisabled(bool(sim->Active()));
    if (ui::BeginCombo("Режим",n.GetMode(mode).name.c_str()))
    {
        for (int i=0;i<n.ModeCount();++i)
            if (ui::Selectable(n.GetMode(i).name.c_str(),mode==i)) mode=i;
        ui::EndCombo();
    }
    auto m=n.GetMode(mode);
    bool edit=Number("Бит/с",m.rate,1,1e10,1000);
    edit|=Number("Частота, Гц",m.frequency,1e6,1e12,1e6);
    edit|=Number("Полоса, Гц",m.bandwidth,1,1e10,1000);
    edit|=Number("Излучение, Вт",m.watts,.01,1e6);
    edit|=Number("Передача, Вт",m.transmit,m.watts,1e6);
    m.transmit=std::max(m.transmit,m.watts);
    edit|=Number("Приём, Вт",m.receive,.01,1e5);
    edit|=Number("Предел BER",m.maxBer,0,.1,1e-7);
    if (edit) pending=[this,m,id=mode]{sim->EditNetwork().ConfigureMode(id,m);};
    ui::EndDisabled();
}

void GuiApp::Environment()
{
    auto& n=sim->Net();
    Heading("Среда и события");
    bool automatic=n.AutomaticEvents();
    if (ui::Checkbox("Автоматические события",&automatic)) pending=[this,automatic]{sim->SetAutomatic(automatic);};
    ui::Combo("Воздействие",&source,"Буря\0Помеха\0Отказ терминала\0Сбой питания\0");
    auto z=n.Sources().at(source);
    auto oldTarget=z.target;
    PickStation("Область",z.target,true);
    bool change=z.target!=oldTarget;
    if (z.target) change|=Number("Радиус, км",z.radius,0,1e10,1000);
    change|=Number("В сутки",z.perDay,0,100,.1);
    change|=Number("Длительность, с",z.duration,.1,Day,30);
    change|=Number("Сила",z.strength,0,10,.1);
    if (z.kind==Hazard::Noise)
    {
        if (ui::BeginCombo("Диапазон",z.band<0 ? "Все" : n.GetMode(z.band).name.c_str()))
        {
            if (ui::Selectable("Все",z.band<0)) { z.band=-1; change=true; }
            for (int i=0;i<n.ModeCount();++i)
                if (ui::Selectable(n.GetMode(i).name.c_str(),z.band==i)) { z.band=i; change=true; }
            ui::EndCombo();
        }
    }
    if (change) pending=[this,index=source,z]{sim->ConfigureSource(index,z);};
    ui::SliderInt("Интервал, ч",&interval,1,168);
    ui::Text("Вероятность за %d ч    %.2f%%",interval,automatic ? 100*z.Probability(interval*3600.) : 0.);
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
    ui::BeginDisabled(bool(sim->Active()));
    if (ui::Button("Добавить объект")) pending=[this]{
        auto& world=sim->Net().Environment();
        auto st=world.At(body,sim->Now());
        st.p=st.p+offset; st.v=st.v+velocity;
        newSite.body=sim->EditNetwork().Launch(objectName,st,radius,sim->Now(),asteroid);
        focus=body; pan={}; scale=1;
    };
    ui::EndDisabled();
    for (int i=Natural;i<n.Environment().Count();++i)
        ui::Text("%s   %s",n.Environment().Name(i).c_str(),n.Environment().Exists(i,sim->Now()) ? "В полёте":"Столкновение");
}
