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

void GuiApp::Save(int address, Id id)
{
    pendingUi = [this, address, id]
    {
        auto* file = sim->Net().Get(address).Find(id);
        if (!file) throw std::runtime_error("Файл больше недоступен");
        Output(*file);
    };
}

void GuiApp::Jobs()
{
    auto& n=sim->Net();
    Heading(sending ? "Отправка файла" : "Запрос данных");
    if (ui::SmallButton("Изменить станции")) ui::OpenPopup("Адреса");
    if (ui::BeginPopup("Адреса"))
    {
        if (!sending) PickStation("Инициатор", selected);
        if (PickStation(sending ? "Получатель" : "Исполнитель", peer) && !sending)
        {
            fileId = 0;
            kind = n.Get(peer).settings.science ? 0 : 2;
        }
        if (ui::Button("Готово")) ui::CloseCurrentPopup();
        ui::EndPopup();
    }
    const auto& a = n.Get(selected);
    const auto& b = n.Get(peer);
    ui::TextWrapped("%s   >   %s", a.name.c_str(), b.name.c_str());
    if (!sending && selected != peer) ui::TextDisabled("Ответ вернётся инициатору");
    ui::Separator();
    auto& world = n.Environment();
    int target = b.site.body < Natural ? b.site.body : world.Primary(b.site.body, playback.Time());
    if (!sending)
    {
        ui::BeginDisabled(!b.settings.science);
        ui::RadioButton("Снимок", &kind, 0);
        ui::SameLine();
        ui::RadioButton("Телеметрия", &kind, 1);
        ui::EndDisabled();
        ui::SameLine();
        ui::RadioButton("Файл", &kind, 2);
        if (!b.settings.science && kind != 2) Note("У станции нет научных приборов.");
        if (kind == 0 && b.settings.science)
            ui::TextDisabled("%s · %s",
                             b.site.body < Natural && !b.site.height ? "Панорама поверхности" : "Вид с орбиты",
                             world.Name(target).c_str());
        if (kind == 2)
        {
            if (!b.Find(fileId)) fileId = 0;
            for (auto& f : b.files)
                if (ui::RadioButton((f.name + "  #" + std::to_string(f.id)).c_str(), fileId == f.id))
                    fileId = f.id;
            if (!b.files.GetLength()) Note("У исполнителя пока нет файлов.");
        }
    }
    else if (auto* file = a.Find(fileId))
        ui::TextWrapped("%s   /   %zu Б", file->name.c_str(), file->bytes.size());
    ui::Checkbox("Наблюдать за выполнением", &observe);
    if (observe)
    {
        ui::Indent();
        ui::Checkbox("Камера", &followView);
        ui::SameLine();
        ui::Checkbox("Автотемп", &followTime);
        ui::Unindent();
    }
    if (ui::CollapsingHeader("Приоритет и сроки"))
    {
        ui::SliderInt("Приоритет", &priority, 0, 10);
        ui::SliderInt("Доставка, ч", &deadline, 0, 96);
        ui::SliderInt("Хранение, ч", &lifetime, 1, 168);
        if (!deadline) Note("Без срока доставки");
        if (deadline > lifetime) Note("Хранение закончится раньше срока доставки.");
    }
    ui::BeginDisabled(sending     ? selected == peer || !a.Find(fileId)
                      : kind == 2 ? !b.Find(fileId)
                                  : !b.settings.science);
    if (Primary(sending ? "Отправить" : "Подтвердить запрос"))
    {
        Request r;
        r.client=selected; r.worker=peer; r.priority=priority; r.target=target;
        r.file = kind == 2 || sending ? fileId : 0;
        r.science = Kind(kind);
        pending = [this, r, send = sending]() mutable
        {
            if (deadline) r.deadline = sim->Now() + deadline * 3600.;
            r.expires = sim->Now() + lifetime * 3600.;
            if (!send && r.file && !sim->Net().Get(r.worker).Find(r.file))
                throw std::runtime_error("Файл недоступен");
            StartWatch(send
                           ? sim->SendFile(r.client, r.worker, r.file, lifetime * 3600., r.priority, r.deadline)
                           : sim->Submit(r));
        };
    }
    ui::EndDisabled();
    ui::SameLine();
    if (ui::Button("Отмена")) Open(Node);
}

void GuiApp::FileList()
{
    Heading("Файлы");
    PickStation("Станция", selected);
    auto& s = sim->Net().Get(selected);
    ui::Text("%zu / %zu КиБ", s.Used() / 1024, s.settings.memory / 1024);
    if (ui::Button("Импортировать файл"))
        pendingUi = [this, id = selected]
        {
            if (auto path = ImportPath())
            {
                auto size = std::filesystem::file_size(*path);
                if (size > sim->Net().Get(id).Free() || size > UINT32_MAX)
                    throw std::runtime_error("Не хватает места для файла");
                std::string data(std::size_t(size), '\0');
                std::ifstream file(*path, std::ios::binary);
                if (!file.read(data.data(), std::streamsize(size))) throw std::runtime_error("Ошибка чтения");
                pending = [this, id, name = path->filename().string(), data = std::move(data)]() mutable
                { sim->ImportFile(id, name, std::move(data)); };
            }
        };
    for (auto& f:s.files)
    {
        ui::PushID(int(f.id));
        ui::TextWrapped("%s  ·  %zu Б",f.name.c_str(),f.bytes.size());
        if (ui::IsItemHovered()) ui::SetTooltip("SHA-256\n%s",f.hash.c_str());
        if (ui::SmallButton("Сохранить")) Save(selected, f.id);
        ui::SameLine();
        if (ui::SmallButton("Отправить"))
        {
            fileId = f.id;
            Pick(Tool::Send);
        }
        ui::PopID();
    }
}

void GuiApp::Stations()
{
    auto& n=sim->Net();
    Heading("Станции");
    if (PickStation("Станция", selected)) highlight = true;
    auto& s=n.Get(selected);
    ui::Text("%s   /   №%d",n.Environment().Name(s.site.body).c_str(),s.id);
    ui::ProgressBar(float(s.state.charge/s.settings.capacity),{-1,14});
    ui::Text("Заряд %.1f кДж    Выработка %.1f Вт",s.state.charge/1000,n.Generation(s.id,playback.Time()));
    ui::Text("Свободно %zu КиБ    Заданий %zu",s.Free()/1024,s.queue.GetLength());
    ui::BeginDisabled(bool(sim->Active()));
    StationSettings settings=s.settings;
    double charge=s.state.charge;
    std::optional<double> overrideCharge;
    bool edited=ui::Checkbox("Включена",&settings.enabled);
    if (edited && !settings.enabled)
    {
        edited = false;
        ui::OpenPopup("Отключение станции");
    }
    if (ui::BeginPopup("Отключение станции"))
    {
        ui::Text("Отключить станцию №%d?", s.id);
        if (Primary("Отключить"))
        {
            settings.enabled = false;
            edited = true;
            ui::CloseCurrentPopup();
        }
        ui::SameLine();
        if (ui::Button("Отмена")) ui::CloseCurrentPopup();
        ui::EndPopup();
    }
    ui::SameLine(); edited|=ui::Checkbox("Ретрансляция",&settings.relay);
    edited|=ui::Checkbox("Научные приборы",&settings.science);
    if (ui::CollapsingHeader("Питание и память"))
    {
        edited|=Number("Ёмкость, Дж",settings.capacity,1,1e9,1000);
        charge=std::min(charge,settings.capacity);
        if (Number("Заряд, Дж",charge,0,settings.capacity,1000))
        {
            overrideCharge=charge;
            edited=true;
        }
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
    if (edited) pending=[this,id=selected,settings,overrideCharge]{
        sim->EditNetwork().ConfigureStation(id,settings,overrideCharge);
    };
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
    if (ui::Button("Новая станция")) Open(AddSite);
    ui::EndDisabled();
    if (sim->Active()) Note("Сеть можно редактировать между операциями.");
}

void GuiApp::PlaceSite()
{
    ui::BeginDisabled(bool(sim->Active()));
    Heading("Новая станция");
    ui::InputText("Название",stationName,sizeof(stationName));
    PickBody("Объект",newSite.body);
    if (newSite.body<Natural)
    {
        Number("Долгота",newSite.longitude,-180,180);
    }
    ui::Checkbox("Связать со всеми в обе стороны", &connectNew);
    if (Primary("Разместить")) pending=[this]{
        if (!sim->Net().Environment().Exists(newSite.body,playback.Time())) throw std::runtime_error("Объект недоступен");
        selected = sim->EditNetwork().Add(stationName, newSite, connectNew);
        schematic = false;
        ValidateSelection();
        Open(Node);
    };
    ui::EndDisabled();
    if (sim->Active()) Note("Сеть можно редактировать между операциями.");
}

namespace
{
void TerminalInfo(const char* side, Terminal status, bool empty)
{
    const char* names[] = {"", "станция отключена", "объект недоступен", "отказ терминала", "сбой питания"};
    if (status != Terminal::Ready) ui::TextColored(Tint(Red), "%s · %s", side, names[int(status)]);
    if (empty) ui::TextColored(Tint(Red), "%s · батарея разряжена", side);
}

void Direction(const Network& n, const DirectionReport& d)
{
    ui::Separator();
    const char* state = d.arc == ArcState::Missing    ? "дуга отсутствует"
                        : d.arc == ArcState::Disabled ? "отключено вручную"
                        : d.active                    ? "канал открыт"
                                                      : "канал закрыт";
    ui::TextColored(Tint(d.active ? Green : Red), "%d > %d    %s", d.from, d.to, state);
    ui::Text("%.0f км   /   %.6g с", d.distance, d.delay);
    ui::PushID(d.from);
    for (int i = 0; i < n.ModeCount(); ++i)
    {
        const auto& m = n.GetMode(i);
        const auto& r = d.modes.Get(i);
        if (i == 0)
        {
            TerminalInfo("Передатчик", r.sender, n.Get(d.from).state.charge <= 0);
            TerminalInfo("Приёмник", r.receiver, n.Get(d.to).state.charge <= 0);
        }
        ui::PushID(i);
        ui::TextColored(Tint(r.radio.usable ? Green : Muted), "%s · %s", m.name.c_str(),
                        r.radio.usable ? "радиосвязь возможна" : "нет радиосвязи");
        if (!r.txSupported) Note("Передатчик не поддерживает режим");
        if (!r.rxSupported) Note("Приёмник не поддерживает режим");
        if (r.coincident) Note("Расстояние меньше 1 м");
        if (r.obstruction >= 0)
            ui::TextColored(Tint(Red), "Сигнал перекрывает объект «%s»",
                            n.Environment().Name(r.obstruction).c_str());
        if (r.noiseLoss > 0) ui::Text("Помеха · потери %.1f дБ", r.noiseLoss);
        if (r.stormLoss > 0) ui::Text("Солнечная буря · потери %.1f дБ", r.stormLoss);
        if (r.rateExceeded)
        {
            Note("Не хватает мощности для заданной скорости");
            ui::TextWrapped("%.3g бит/с > предела %.3g бит/с", m.rate, r.capacity);
        }
        if (r.berExceeded) ui::TextColored(Tint(Red), "BER %.3g > %.3g", r.radio.ber, m.maxBer);
        if (std::isfinite(r.marginDb)) ui::Text("Запас %.2f дБ", r.marginDb);
        if (r.evaluated && ui::TreeNode("Параметры сигнала"))
        {
            ui::TextWrapped("Мощность на входе %.4g Вт", r.signal);
            ui::TextWrapped("Минимум по Шеннону %.4g Вт", r.minimumPower);
            ui::TextWrapped("Скорость %.4g бит/с, предел %.4g", m.rate, r.capacity);
            ui::TextWrapped("BER %.4g, предел %.4g", r.radio.ber, m.maxBer);
            ui::TreePop();
        }
        ui::PopID();
    }
    ui::PopID();
}
} // namespace

void GuiApp::Channels()
{
    auto& n=sim->Net();
    Heading("Направленная связь");
    if (PickStation("Откуда", selected)) highlight = true;
    PickStation("Куда",peer);
    if (selected==peer) { Note("Выберите две разные станции."); return; }
    if (ui::Button("Поменять направление")) std::swap(selected,peer);
    auto a=selected,b=peer;
    const auto& forward = n.Describe(a, b);
    bool enabled = forward.arc == ArcState::Enabled;
    ui::TextDisabled("Срез сети %.3f с", sim->Now());
    for (auto from : {a, b})
    {
        int to = from == a ? b : a;
        auto& d = n.Describe(from, to);
        bool exists = d.arc != ArcState::Missing, on = d.arc == ArcState::Enabled;
        ui::PushID(from);
        ui::Separator();
        ui::TextColored(Tint(d.active ? Green : Muted), "%d > %d    %s   %.5g с", from, to,
                        !exists    ? "нет дуги"
                        : !on      ? "отключено"
                        : d.active ? "доступно"
                                   : "закрыто",
                        d.delay);
        mapview::Direction state;
        state.Read(d);
        if (on && !d.active) Note(state.reason);
        if (d.best >= 0)
            ui::Text("Режим · %s   /   запас %.2f дБ", n.GetMode(d.best).name.c_str(), state.margin);
        if (on && !d.active && from == a)
        {
            auto& profile = n.Inspect(a, b, std::chrono::steady_clock::now() + std::chrono::milliseconds(2));
            double next = INFINITY;
            for (auto& window : profile.contacts)
                if (window.time.end > playback.Time()) next = std::min(next, window.time.begin);
            if (std::isfinite(next) && next <= profile.through)
                ui::Text("Окно передачи через %.1f с", std::max(0., next - playback.Time()));
            else
                Note(profile.through >= profile.until ? "На горизонте прогноза нет окон."
                                                      : "Расчёт окна передачи...");
        }
        int blocker = state.blocker;
        if (blocker >= 0 && ui::Button(("К препятствию · " + n.Environment().Name(blocker)).c_str()))
            Centre(blocker);
        ui::BeginDisabled(bool(sim->Active()));
        if (ui::Button(on ? "Отключить" : exists ? "Включить" : "Создать")) ui::OpenPopup("Изменение");
        if (exists)
        {
            ui::SameLine();
            if (ui::Button("Удалить")) ui::OpenPopup("Удаление");
        }
        for (bool remove : {false, true})
            if (ui::BeginPopup(remove ? "Удаление" : "Изменение"))
            {
                ui::Text("%s только %d > %d?", remove ? "Удалить" : on ? "Отключить" : "Открыть", from, to);
                if (Primary("Подтвердить"))
                {
                    pending = [this, from, to, on, remove]
                    {
                        auto& net = sim->EditNetwork();
                        if (remove)
                            net.Disconnect(from, to);
                        else
                            net.Connect(from, to, !on);
                    };
                    ui::CloseCurrentPopup();
                }
                ui::SameLine();
                if (ui::Button("Отмена")) ui::CloseCurrentPopup();
                ui::EndPopup();
            }
        ui::EndDisabled();
        if (ui::TreeNode("Диагностика"))
        {
            Direction(n, d);
            ui::TreePop();
        }
        ui::PopID();
    }
    if (sim->Active()) Note("Редактирование доступно между операциями.");
    Note("Окно связи не гарантирует доставку. Энергия, память и сроки проверяются при планировании.");
    if (enabled && ui::CollapsingHeader("Прогноз для прямого направления"))
    {
        ui::Separator();
        Overline("ОКНА ОТ НАЧАЛА СЦЕНАРИЯ");
        const auto& profile=n.Inspect(a,b,std::chrono::steady_clock::now()+std::chrono::milliseconds(2));
        const bool ready=profile.through>=profile.until;
        if (!ready) Note("Вычисляются окна связи...");
        for (int i=0;i<n.ModeCount();++i)
        {
            ui::Text("%d > %d · %s", a, b, n.GetMode(i).name.c_str());
            if (!ready) continue;
            int count=0;
            for (auto& w:profile.contacts)
                if (w.mode==i && w.time.end>playback.Time() && count++<4)
                    ui::Text("  %.3f – %.3f ч",w.time.begin/3600,w.time.end/3600);
            if (!count) Note("Нет окон на текущем горизонте");
        }
    }
    ui::Separator();
    if (!ui::CollapsingHeader("Радиорежимы сети")) return;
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
    if (ui::Combo("Воздействие", &source, "Буря\0Помеха\0Отказ терминала\0Сбой питания\0")) draft.reset();
    if (!draft) draft = n.Sources().at(source);
    auto& z = *draft;
    PickStation("Область",z.target,true);
    if (z.target) Number("Радиус, км", z.radius, 0, 1e10, 1000);
    Number("Длительность, с", z.duration, .1, Day, 30);
    Number("Сила", z.strength, 0, 10, .1);
    if (z.kind==Hazard::Noise)
    {
        if (ui::BeginCombo("Диапазон",z.band<0 ? "Все" : n.GetMode(z.band).name.c_str()))
        {
            if (ui::Selectable("Все", z.band < 0))
            {
                z.band = -1;
            }
            for (int i=0;i<n.ModeCount();++i)
                if (ui::Selectable(n.GetMode(i).name.c_str(), z.band == i))
                {
                    z.band = i;
                }
            ui::EndCombo();
        }
    }
    if (Primary("Запустить вручную")) ui::OpenPopup("Воздействие");
    if (ui::BeginPopup("Воздействие"))
    {
        ui::Text("Область · %s, %.2f с", z.target ? n.Get(z.target).name.c_str() : "Вся сеть", z.duration);
        if (Primary("Подтвердить"))
        {
            pending = [this, z] { sim->Trigger(z); };
            ui::CloseCurrentPopup();
        }
        ui::SameLine();
        if (ui::Button("Отмена")) ui::CloseCurrentPopup();
        ui::EndPopup();
    }
    if (!source)
    {
        Note("Янтарный фронт идёт со скоростью света, лиловый — 800 км/с. Кольца показывают сечение волны.");
        if (selected != peer)
        {
            auto& w = n.Environment();
            Vec p = w.Position(n.Get(selected).site, playback.Time()),
                q = w.Position(n.Get(peer).site, playback.Time());
            ui::Text("Линия %d > %d   /   задержки фронтов", selected, peer);
            ui::Text("ЭМ %.2f с    Плазма %.2f ч", StormDelay(p, q, false), StormDelay(p, q, true) / 3600);
        }
    }
    ui::Separator();
    Overline("СЛУЧАЙНЫЕ СОБЫТИЯ ЭТОГО ТИПА");
    Number("В сутки", z.perDay, 0, 100, .1);
    ui::SliderInt("Интервал, ч",&interval,1,168);
    ui::Text("Вероятность за %d ч    %.2f%%",interval,automatic ? 100*z.Probability(interval*3600.) : 0.);
    Note("Нулевая частота выключает этот источник. Разовый запуск не меняет расписание.");
    if (ui::Button("Применить к источнику"))
        pending = [this, index = source, z] { sim->ConfigureSource(index, z); };
    ui::Separator();
    if (ui::Button("Аппарат или астероид")) Open(Launch);
    for (int i = Natural; i < n.Environment().Count(); ++i)
    {
        ui::PushID(i);
        if (ui::Selectable((n.Environment().Name(i) +
                            (n.Environment().Exists(i, playback.Time()) ? " · В полёте" : " · Столкновение"))
                               .c_str()))
            SelectBody(i);
        ui::PopID();
    }
}

void GuiApp::LaunchForm()
{
    auto& n = sim->Net();
    Heading("Запуск объекта");
    if (sim->Active())
    {
        Note("Идёт операция. Дождитесь её окончания, чтобы начать размещение.");
        if (ui::Button("Пауза после операции"))
        {
            Open(Hidden);
            stopWhenIdle = running = true;
        }
        return;
    }
    ui::InputText("Имя",objectName,sizeof(objectName));
    ui::Checkbox("Астероид",&asteroid);
    int before = body;
    PickBody("Относительно",body);
    bool changed = before != body;
    ui::SameLine();
    if (ui::SmallButton("Фокус")) Centre(body);
    changed |= Number("Радиус, км", radius, .001, 1e5, .1);
    Note("На карте потяните от точки старта в обратную сторону. Можно указать начало и конец двумя кликами.");
    ui::SliderFloat("км/с на px", &pull, .001f, 5.f, "%.3f",
                    ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    double xy[] = {offset.x, offset.y}, v[] = {velocity.x, velocity.y};
    ui::PushItemWidth(-1);
    Overline("СМЕЩЕНИЕ X Y, КМ");
    if (ui::InputScalarN("##position", ImGuiDataType_Double, xy, 2, nullptr, nullptr, "%.9g"))
    {
        offset = {xy[0], xy[1]};
        changed = true;
    }
    Overline("СКОРОСТЬ X Y, КМ/С");
    if (ui::InputScalarN("##velocity", ImGuiDataType_Double, v, 2, nullptr, nullptr, "%.9g"))
    {
        velocity = {v[0], v[1]};
        changed = true;
    }
    ui::PopItemWidth();
    if (selected != peer && ui::CollapsingHeader("Расстояние до линии связи"))
    {
        PickStation("Откуда", selected);
        PickStation("Куда", peer);
        auto& w = n.Environment();
        auto a = w.Position(n.Get(selected).site, playback.Time()),
             b = w.Position(n.Get(peer).site, playback.Time());
        auto p = w.At(body, playback.Time()).p + offset;
        ui::Text("До луча на старте %.2f км", SegmentDistance(a, b, p));
    }
    if (changed) UpdatePreview();
    if (!preview)
    {
        Note("Проверьте опору и координаты старта.");
        return;
    }
    ui::Text("Скорость %.4g км/с", velocity.Length());
    if (std::isfinite(preview->collision))
        ui::TextColored(Tint(Red), "Столкновение через %.2f с", preview->collision - preview->born);
    else
        Note("Пунктир показывает прогноз на ближайший час.");
    if (Primary("Запустить"))
        pending = [this, t = preview->born, initial = preview->track.Get(0)]
        {
            if (sim->Now() != t || !sim->Net().Environment().Exists(body, t))
                throw std::runtime_error("Проверьте время и опору запуска");
            newSite.body = sim->EditNetwork().Launch(objectName, initial, radius, t, asteroid);
            SelectBody(newSite.body);
        };
    ui::SameLine();
    if (ui::Button("Отмена")) Open(Hidden);
}
