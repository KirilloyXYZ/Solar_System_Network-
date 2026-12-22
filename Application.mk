# Сборка интерфейса и экспериментов для macOS на Apple Silicon.
IMGUI = third_party/imgui
GLFW = third_party/glfw
UI_FLAGS = -I$(IMGUI) -I$(IMGUI)/backends -I$(GLFW)/include
UI_LIBS = -framework Cocoa -framework Metal -framework QuartzCore -framework IOKit -framework CoreVideo -framework UniformTypeIdentifiers
UI_SRC = $(wildcard gui/*.cpp gui/*.mm)
UI_OBJ = $(addprefix build/ui/,$(addsuffix .o,$(basename $(UI_SRC))))
VENDOR = imgui imgui_widgets imgui_tables imgui_draw backends/imgui_impl_glfw backends/imgui_impl_metal
VENDOR_OBJ = $(addprefix build/ui/vendor/,$(addsuffix .o,$(VENDOR)))
MODEL_OBJ = $(addprefix build/model/,$(CORE:.cpp=.o))
APP = build/Solar System Network.app
RES = $(APP)/Contents/Resources
EXE = $(APP)/Contents/MacOS
.NOTPARALLEL:
.PHONY: gui run experiments compare regression verify smoke measurements

gui: build/solar gui/assets/Info.plist gui/assets/DroidSans.ttf $(wildcard data/kernels/*)
	mkdir -p "$(RES)/kernels" "$(EXE)"
	cp build/solar "$(EXE)/Solar System Network"
	cp gui/assets/Info.plist "$(APP)/Contents/Info.plist"
	cp gui/assets/DroidSans.ttf gui/assets/FONT-LICENSE.txt "$(RES)/"
	cp data/kernels/* "$(RES)/kernels/"
	codesign --force --sign - "$(APP)"

run: gui
	open "$(APP)"

build/solar: $(UI_OBJ) $(VENDOR_OBJ) $(MODEL_OBJ) $(GLFW)/lib/libglfw3.a $(LIBS)
	$(CXX) $(LDFLAGS) $^ $(UI_LIBS) -o "$@"

build/model/%.o: %.cpp Makefile Application.mk
	@mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(FLAGS) -MMD -MP -c $< -o $@
build/ui/gui/%.o: gui/%.cpp Makefile Application.mk
	@mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(FLAGS) $(UI_FLAGS) -MMD -MP -c $< -o $@
build/ui/gui/%.o: gui/%.mm Makefile Application.mk
	@mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(FLAGS) $(UI_FLAGS) -fobjc-arc -MMD -MP -c $< -o $@
build/ui/vendor/%.o: $(IMGUI)/%.cpp
	@mkdir -p "$(@D)"
	$(CXX) -std=c++17 -O2 $(UI_FLAGS) -MMD -MP -c $< -o $@
build/ui/vendor/%.o: $(IMGUI)/%.mm
	@mkdir -p "$(@D)"
	$(CXX) -std=c++17 -O2 $(UI_FLAGS) -fobjc-arc -MMD -MP -c $< -o $@

experiments: build/experiments
build/experiments: experiments/main.cpp $(MODEL_OBJ) $(LIBS)
	$(CXX) $(CPPFLAGS) $(FLAGS) $^ -o $@
compare: experiments
	./build/experiments
measurements: | build
	$(CXX) $(FLAGS) tests/Measurements.cpp -o build/measurements
	./build/measurements
regression: $(MODEL_OBJ) | build
	$(CXX) $(CPPFLAGS) $(FLAGS) tests/Regression.cpp $(MODEL_OBJ) $(LIBS) -o build/regression
	./build/regression
smoke: $(MODEL_OBJ) $(VENDOR_OBJ) $(filter-out build/ui/gui/main.o build/ui/gui/Dialogs.o,$(UI_OBJ)) | build
	$(CXX) $(CPPFLAGS) $(FLAGS) $(UI_FLAGS) tests/GuiSmoke.cpp $(filter-out build/ui/vendor/backends/%,$^) $(LIBS) -o build/smoke
	./build/smoke

verify: run_tests measurements regression check smoke gui experiments
	@for trial in 0 1 2 3; do ./build/experiments 17 42 2027-03-01 $$trial || exit 1; done

-include $(MODEL_OBJ:.o=.d) $(UI_OBJ:.o=.d) $(VENDOR_OBJ:.o=.d)
