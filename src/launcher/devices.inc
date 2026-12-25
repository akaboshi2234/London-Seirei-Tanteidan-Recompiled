    // Keyboard and each gamepad family keep their own saved layout. The live
    // keys/buttons/dead fields always mirror the preset of the device family
    // currently in use, so input() keeps working unchanged.
    static constexpr int controlsSchema=3;
    static constexpr const char* deviceFamilies[]={"keyboard","playstation","xbox","nintendo","generic"};
    json layouts=json::object();
    Str activeDevice="keyboard";
    Str detectedInput;

    // Schema 1 and 2 stored 14 actions; schema 3 adds fast-forward and rewind
    // at indices 14/15. Older arrays keep their 14 bindings and receive the
    // new defaults.
    static bool parseLayoutArray(const json& value,std::array<int,actionCount>& out){
        if(!value.is_array() || (value.size()!=14 && value.size()!=actionCount))return false;
        for(size_t i=0;i<value.size();++i){
            if(!value[i].is_number_integer())return false;
            out[i]=value[i].get<int>();
        }
        return true;
    }
    static bool sameLayoutArray(const json& value,const std::array<int,actionCount>& expected){
        std::array<int,actionCount> values{};
        return parseLayoutArray(value,values) && values==expected;
    }
    // The player's confirm/cancel defaults follow the controller family:
    // Xbox/PlayStation/generic use the bottom face button (A/Cross) to confirm
    // and the right one (B/Circle) to cancel; Nintendo uses the right A to
    // confirm and the bottom B to cancel.
    std::array<int,actionCount> familyButtons(const Str& family)const{
        auto result=defaultButtons;
        if(family!="nintendo")std::swap(result[0],result[1]);
        return result;
    }
    json defaultLayout(const Str& family=Str{})const{
        return json{{"keys",defaultKeys},{"buttons",familyButtons(family)},{"dead",22}};
    }
    // Layouts saved before the family-aware default are identical to the old
    // default layout. Treat those as untouched so existing customized layouts
    // stay as they are while never-edited devices get the new defaults.
    bool oldDefaultLayout(const json& source)const{
        if(!source.is_object())return false;
        if(source.contains("keys") && !sameLayoutArray(source["keys"],defaultKeys))return false;
        if(source.contains("buttons") && !sameLayoutArray(source["buttons"],defaultButtons))return false;
        if(source.contains("dead") && (!source["dead"].is_number_integer() || source["dead"].get<int>()!=22))return false;
        return source.contains("keys") || source.contains("buttons");
    }
    json sanitizedLayout(const json& source,const Str& family=Str{})const{
        json layout=defaultLayout(family);
        if(!source.is_object())return layout;
        std::array<int,actionCount> values=defaultKeys;
        if(source.contains("keys") && parseLayoutArray(source["keys"],values))layout["keys"]=values;
        values=familyButtons(family);
        if(source.contains("buttons") && parseLayoutArray(source["buttons"],values))layout["buttons"]=values;
        if(source.contains("dead") && source["dead"].is_number_integer())
            layout["dead"]=std::clamp(source["dead"].get<int>(),0,90);
        return layout;
    }
    void applyLayout(const json& layout){
        std::array<int,actionCount> values=keys;
        if(layout.contains("keys") && parseLayoutArray(layout["keys"],values))keys=values;
        values=buttons;
        if(layout.contains("buttons") && parseLayoutArray(layout["buttons"],values))buttons=values;
        if(layout.contains("dead") && layout["dead"].is_number_integer())
            dead=std::clamp(layout["dead"].get<int>(),0,90);
    }
    void rememberLayout(){
        if(!layouts.contains(activeDevice) || !layouts[activeDevice].is_object())
            layouts[activeDevice]=defaultLayout(activeDevice);
        layouts[activeDevice]={{"keys",keys},{"buttons",buttons},{"dead",dead}};
    }
    // Schema 1 (v0.4.1 and older) stored one shared layout in profiles 1-4
    // plus top-level keys/buttons/dead mirrors. Keep the layout that was in
    // use and seed every family with it. Schema 2 kept per-device presets
    // without the fast-forward/rewind actions; both migrate to schema 3.
    void loadControls(const json& config){
        layouts=json::object();
        for(const char* family:deviceFamilies)layouts[family]=defaultLayout(family);
        activeDevice="keyboard";
        const bool modern=config.contains("controls") &&
            config["controls"].is_object() && config["controls"].contains("devices") &&
            config["controls"]["devices"].is_object();
        if(modern){
            const auto& saved=config["controls"]["devices"];
            for(const char* family:deviceFamilies)
                if(saved.contains(family))
                    layouts[family]=oldDefaultLayout(saved[family])?defaultLayout(family):sanitizedLayout(saved[family],family);
            if(config["controls"].contains("active") && config["controls"]["active"].is_string()){
                const Str active=config["controls"]["active"].get<Str>();
                if(std::any_of(std::begin(deviceFamilies),std::end(deviceFamilies),
                               [&](const char* family){return active==family;}))
                    activeDevice=active;
            }
        }else{
            json legacy=json::object();
            if(config.contains("profiles") && config["profiles"].is_object()){
                int selected=1;
                if(config.contains("profile") && config["profile"].is_number_integer())
                    selected=std::clamp(config["profile"].get<int>(),1,4);
                const Str key=std::to_string(selected);
                if(config["profiles"].contains(key))legacy=config["profiles"][key];
            }
            const bool untouched=oldDefaultLayout(legacy);
            json layout=untouched?defaultLayout("keyboard"):sanitizedLayout(legacy,"keyboard");
            std::array<int,actionCount> values=layout["keys"].get<std::array<int,actionCount>>();
            if(config.contains("keys") && parseLayoutArray(config["keys"],values))layout["keys"]=values;
            values=layout["buttons"].get<std::array<int,actionCount>>();
            if(config.contains("buttons") && parseLayoutArray(config["buttons"],values))layout["buttons"]=values;
            if(config.contains("dead") && config["dead"].is_number_integer())
                layout["dead"]=std::clamp(config["dead"].get<int>(),0,90);
            for(const char* family:deviceFamilies)
                layouts[family]=untouched?defaultLayout(family):layout;
        }
        applyLayout(layouts[activeDevice]);
    }
    void useDevice(const Str& family){
        if(family==activeDevice || !layouts.contains(family))return;
        rememberLayout();
        activeDevice=family;
        applyLayout(layouts[activeDevice]);
        detectedInput.clear();
    }
    static Str classifyPad(SDL_Gamepad* gamepad){
        if(!gamepad)return "generic";
        switch(SDL_GetGamepadType(gamepad)){
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4:
        case SDL_GAMEPAD_TYPE_PS5:
            return "playstation";
        case SDL_GAMEPAD_TYPE_XBOX360:
        case SDL_GAMEPAD_TYPE_XBOXONE:
            return "xbox";
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            return "nintendo";
        default:break;
        }
        const char* raw=SDL_GetGamepadName(gamepad);
        Str name=raw?raw:"";
        std::transform(name.begin(),name.end(),name.begin(),
                       [](unsigned char c){return char(std::tolower(c));});
        auto has=[&](const char* word){return name.find(word)!=Str::npos;};
        if(has("playstation")||has("dualsense")||has("dualshock")||has("sony")||has("ps3")||has("ps4")||has("ps5"))
            return "playstation";
        if(has("xbox")||has("xinput")||has("microsoft"))return "xbox";
        if(has("nintendo")||has("switch")||has("joy-con")||has("joycon")||has("gamecube"))return "nintendo";
        switch(SDL_GetGamepadVendor(gamepad)){
        case 0x054C:return "playstation";
        case 0x045E:return "xbox";
        case 0x057E:return "nintendo";
        default:return "generic";
        }
    }
    Str padFamily()const{return classifyPad(pad);}
    Str familyShortName(const Str& family){
        if(family=="playstation")return tr("familyPlayStation");
        if(family=="xbox")return tr("familyXbox");
        if(family=="nintendo")return tr("familyNintendo");
        return tr("familyGeneric");
    }
    Str familyLongName(const Str& family){
        if(family=="keyboard")return tr("deviceKeyboard");
        if(family=="playstation")return tr("devicePlayStation");
        if(family=="xbox")return tr("deviceXbox");
        if(family=="nintendo")return tr("deviceNintendo");
        return tr("deviceGeneric");
    }
    Str deviceName(){
        Str label=familyLongName(activeDevice);
        if(pad && activeDevice!="keyboard" && classifyPad(pad)==activeDevice){
            const char* name=SDL_GetGamepadName(pad);
            if(name && *name)return label+" — "+name;
        }
        return label;
    }
    Str keyName(int scancode){
        if(scancode<=SDL_SCANCODE_UNKNOWN || scancode>=SDL_SCANCODE_COUNT)return tr("unassigned");
        switch(scancode){
        case SDL_SCANCODE_UP:return "↑";
        case SDL_SCANCODE_DOWN:return "↓";
        case SDL_SCANCODE_LEFT:return "←";
        case SDL_SCANCODE_RIGHT:return "→";
        case SDL_SCANCODE_RETURN:return tr("keyEnter");
        case SDL_SCANCODE_KP_ENTER:return tr("keyNumpadEnter");
        case SDL_SCANCODE_BACKSPACE:return tr("keyBackspace");
        case SDL_SCANCODE_SPACE:return tr("keySpace");
        case SDL_SCANCODE_TAB:return tr("keyTab");
        case SDL_SCANCODE_ESCAPE:return tr("keyEscape");
        default:break;
        }
        const char* name=SDL_GetScancodeName(SDL_Scancode(scancode));
        return name && *name?Str(name):tr("unassigned");
    }
    Str padButtonName(int button,const Str& family){
        const bool play=family=="playstation",xbox=family=="xbox",nin=family=="nintendo";
        switch(button){
        case SDL_GAMEPAD_BUTTON_SOUTH:return play?"×":nin?"B":"A";
        case SDL_GAMEPAD_BUTTON_EAST:return play?"○":nin?"A":"B";
        case SDL_GAMEPAD_BUTTON_NORTH:return play?"△":nin?"X":"Y";
        case SDL_GAMEPAD_BUTTON_WEST:return play?"□":nin?"Y":"X";
        case SDL_GAMEPAD_BUTTON_DPAD_UP:return "↑";
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:return "↓";
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:return "←";
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:return "→";
        case SDL_GAMEPAD_BUTTON_START:return xbox?tr("padMenu"):nin?"+":tr("padStart");
        case SDL_GAMEPAD_BUTTON_BACK:return xbox?tr("padView"):nin?"-":tr("padSelect");
        case SDL_GAMEPAD_BUTTON_GUIDE:return tr("padGuide");
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:return xbox?"LB":nin?"L":"L1";
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:return xbox?"RB":nin?"R":"R1";
        case 100:return xbox?"LT":nin?"ZL":"L2";
        case 101:return xbox?"RT":nin?"ZR":"R2";
        case SDL_GAMEPAD_BUTTON_LEFT_STICK:return xbox?"LS":"L3";
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK:return xbox?"RS":"R3";
        default:return std::to_string(button);
        }
    }
    Str keyLabel(int scancode){return trf("keyLabel",keyName(scancode));}
    Str padLabel(int button,const Str& family){
        return trf("buttonLabelFamily",padButtonName(button,family),familyShortName(family));
    }
    Str bindingLabel(int index){
        return activeDevice=="keyboard"?keyLabel(keys[index]):padLabel(buttons[index],activeDevice);
    }
    void verifyControls(){
        json savedLang=lang;
        json savedLayouts=layouts;
        Str savedActive=activeDevice,savedDetected=detectedInput;
        auto savedKeys=keys,savedButtons=buttons;
        int savedDead=dead;
        SDL_Gamepad* savedPad=pad;
        auto restore=[&](){
            if(pad && pad!=savedPad)SDL_CloseGamepad(pad);
            pad=savedPad;
            layouts=savedLayouts;
            activeDevice=savedActive;
            keys=savedKeys;buttons=savedButtons;dead=savedDead;
            detectedInput=savedDetected;
            lang=savedLang;
            capture=-1;
            rememberLayout();
        };
        auto check=[&](bool ok,const Str& message){if(!ok)throw std::runtime_error("Controls regression: "+message);};
        auto captureControls=[&](const char* file){
            const Str savedPage=page;
            page="controls";lastPage.clear();
            menu();
            auto* surface=SDL_RenderReadPixels(renderer,nullptr);
            if(!surface)throw std::runtime_error(SDL_GetError());
            std::error_code ec;
            fs::create_directories("generated",ec);
            SDL_SaveBMP(surface,file);
            SDL_DestroySurface(surface);
            page=savedPage;lastPage.clear();
        };
        // Deterministic pt-BR labels, including the requested capture examples.
        lang=locales.at("pt-BR");
        check(keyLabel(SDL_SCANCODE_Z)=="Tecla Z","key label pt-BR");
        check(keyLabel(SDL_SCANCODE_RETURN)=="Tecla Enter","enter label pt-BR");
        check(keyLabel(SDL_SCANCODE_F3)=="Tecla F3" && keyLabel(SDL_SCANCODE_F2)=="Tecla F2",
              "speed key labels pt-BR");
        check(padLabel(SDL_GAMEPAD_BUTTON_SOUTH,"xbox")=="Botão A (Xbox)","xbox label pt-BR");
        check(padLabel(SDL_GAMEPAD_BUTTON_SOUTH,"playstation")=="Botão × (PlayStation)","playstation label pt-BR");
        check(padLabel(SDL_GAMEPAD_BUTTON_EAST,"nintendo")=="Botão A (Nintendo)","nintendo label pt-BR");
        check(padLabel(101,"xbox")=="Botão RT (Xbox)" && padLabel(100,"xbox")=="Botão LT (Xbox)",
              "xbox trigger labels pt-BR");
        check(padLabel(101,"playstation")=="Botão R2 (PlayStation)" &&
              padLabel(100,"playstation")=="Botão L2 (PlayStation)","playstation trigger labels pt-BR");
        check(padLabel(101,"nintendo")=="Botão ZR (Nintendo)" &&
              padLabel(100,"nintendo")=="Botão ZL (Nintendo)","nintendo trigger labels pt-BR");
        check(lang["actionFast"]=="Acelerar" && lang["actionRewind"]=="Rebobinar",
              "pt-BR action names");
        for(auto& [id,item]:locales)for(auto key:{"actionFast","actionRewind"}){
            if(!item.contains(key) || !item[key].is_string() || item[key].get_ref<const Str&>().empty())
                throw std::runtime_error("Missing locale key "+Str(key)+" in "+id);
        }
        check(defaultKeys[fastAction]==SDL_SCANCODE_F3 && defaultKeys[rewindAction]==SDL_SCANCODE_F2,
              "keyboard speed defaults");
        check(defaultButtons[fastAction]==101 && defaultButtons[rewindAction]==100,
              "gamepad R2/L2 speed defaults");
        lang=locales.at("en-US");
        check(keyLabel(SDL_SCANCODE_Z)=="Key Z","key label en-US");
        check(padLabel(SDL_GAMEPAD_BUTTON_SOUTH,"xbox")=="Button A (Xbox)","xbox label en-US");
        lang=locales.at("pt-BR");
        // Legacy schema (profiles 1-4 + shared top-level mirrors, 14 actions)
        // migrates to schema 3 without losing the active layout and receives
        // the fast-forward/rewind defaults.
        {
            std::array<int,14> oldKeys{SDL_SCANCODE_K,SDL_SCANCODE_L,SDL_SCANCODE_S,SDL_SCANCODE_A,
                SDL_SCANCODE_UP,SDL_SCANCODE_DOWN,SDL_SCANCODE_LEFT,SDL_SCANCODE_RIGHT,
                SDL_SCANCODE_RETURN,SDL_SCANCODE_BACKSPACE,SDL_SCANCODE_Q,SDL_SCANCODE_W,SDL_SCANCODE_1,SDL_SCANCODE_2};
            std::array<int,14> oldButtons{};
            for(int i=0;i<14;i++)oldButtons[i]=defaultButtons[i];
            oldButtons[0]=SDL_GAMEPAD_BUTTON_SOUTH;
            std::array<int,actionCount> expectedKeys{},expectedButtons{};
            for(int i=0;i<14;i++){expectedKeys[i]=oldKeys[i];expectedButtons[i]=oldButtons[i];}
            for(int i=14;i<actionCount;i++){expectedKeys[i]=defaultKeys[i];expectedButtons[i]=defaultButtons[i];}
            json defaultKeys14=json::array(),defaultButtons14=json::array();
            for(int i=0;i<14;i++){defaultKeys14.push_back(defaultKeys[i]);defaultButtons14.push_back(defaultButtons[i]);}
            json legacy;
            legacy["profile"]=2;
            legacy["profiles"]=json::object();
            legacy["profiles"]["1"]=json{{"keys",defaultKeys14},{"buttons",defaultButtons14},{"dead",22}};
            legacy["profiles"]["2"]=json{{"keys",oldKeys},{"buttons",oldButtons},{"dead",35}};
            legacy["keys"]=oldKeys;legacy["buttons"]=oldButtons;legacy["dead"]=35;
            loadControls(legacy);
            check(activeDevice=="keyboard","legacy active device");
            for(const char* family:deviceFamilies){
                const auto& layout=layouts[family];
                check(layout["keys"].get<std::array<int,actionCount>>()==expectedKeys &&
                      layout["buttons"].get<std::array<int,actionCount>>()==expectedButtons &&
                      layout["dead"].get<int>()==35,Str("legacy layout lost for ")+family);
            }
            store();
            check(cfg.value("schema",0)==controlsSchema,"schema written");
            check(!cfg.contains("profiles") && !cfg.contains("profile"),"numeric profiles removed");
            check(cfg["controls"]["devices"]["xbox"]["dead"]==35,"migrated xbox layout written");
            check(command("init"),"reload after migration");
            cfg=state["config"];
            check(cfg.value("schema",0)==controlsSchema,"schema persisted");
            loadControls(cfg);
            check(activeDevice=="keyboard" && dead==35 && keys==expectedKeys,"migrated keyboard reloaded");
            check(layouts["playstation"]["buttons"].get<std::array<int,actionCount>>()==expectedButtons,
                  "migrated gamepad reloaded");
            std::cout<<"PASS controls schema 1 migration keeps legacy layout\n";
        }
        // Schema 2 family presets stored 14 actions per device. They gain the
        // new defaults per device without losing custom bindings or dead zone.
        {
            auto oldLayout=[&](int key0,int button0,int deadZone){
                json keys14=json::array(),buttons14=json::array();
                for(int i=0;i<14;i++){keys14.push_back(defaultKeys[i]);buttons14.push_back(defaultButtons[i]);}
                keys14[0]=key0;buttons14[0]=button0;
                return json{{"keys",keys14},{"buttons",buttons14},{"dead",deadZone}};
            };
            json schema2;
            schema2["schema"]=2;
            schema2["controls"]={{"active","xbox"},{"devices",{
                {"keyboard",oldLayout(SDL_SCANCODE_K,defaultButtons[0],12)},
                {"playstation",oldLayout(SDL_SCANCODE_F,SDL_GAMEPAD_BUTTON_SOUTH,28)},
                {"xbox",oldLayout(SDL_SCANCODE_J,SDL_GAMEPAD_BUTTON_WEST,31)},
                {"nintendo",oldLayout(SDL_SCANCODE_U,SDL_GAMEPAD_BUTTON_NORTH,22)},
                {"generic",oldLayout(SDL_SCANCODE_I,SDL_GAMEPAD_BUTTON_BACK,22)}}}};
            loadControls(schema2);
            check(activeDevice=="xbox" && keys[0]==SDL_SCANCODE_J && buttons[0]==SDL_GAMEPAD_BUTTON_WEST,
                  "schema 2 active preset loaded");
            check(keys[fastAction]==SDL_SCANCODE_F3 && keys[rewindAction]==SDL_SCANCODE_F2,
                  "schema 2 keyboard speed defaults");
            check(buttons[fastAction]==101 && buttons[rewindAction]==100,
                  "schema 2 gamepad speed defaults");
            check(layouts["playstation"]["keys"][fastAction].get<int>()==SDL_SCANCODE_F3 &&
                  layouts["playstation"]["buttons"][fastAction].get<int>()==101 &&
                  layouts["playstation"]["buttons"][rewindAction].get<int>()==100 &&
                  layouts["playstation"]["dead"].get<int>()==28,
                  "schema 2 playstation migrated defaults");
            check(layouts["keyboard"]["keys"][0].get<int>()==SDL_SCANCODE_K &&
                  layouts["keyboard"]["dead"].get<int>()==12,"schema 2 keyboard custom kept");
            store();
            check(cfg.value("schema",0)==controlsSchema,"schema 3 written");
            check(cfg["controls"]["devices"]["xbox"]["buttons"].size()==actionCount &&
                  cfg["controls"]["devices"]["xbox"]["buttons"][fastAction]==101,
                  "schema 3 presets store 16 actions");
            check(command("init") && command("init"),"schema 3 reload");
            cfg=state["config"];
            loadControls(cfg);
            check(layouts["xbox"]["buttons"][fastAction].get<int>()==101 &&
                  layouts["xbox"]["buttons"][rewindAction].get<int>()==100 &&
                  layouts["xbox"]["buttons"][0].get<int>()==SDL_GAMEPAD_BUTTON_WEST &&
                  layouts["xbox"]["dead"].get<int>()==31,"schema 3 xbox reloaded");
            std::cout<<"PASS schema 2 presets gain fast-forward and rewind defaults\n";
        }
        auto attachPad=[&](Uint16 vendor,const char* name){
            SDL_VirtualJoystickDesc desc;
            SDL_INIT_INTERFACE(&desc);
            desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;
            desc.naxes=SDL_GAMEPAD_AXIS_COUNT;
            desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
            desc.vendor_id=vendor;
            desc.product_id=0x1234;
            desc.name=name;
            auto id=SDL_AttachVirtualJoystick(&desc);
            check(id!=0,"virtual gamepad attach");
            events(); // Same hotplug path as a physical controller.
            check(pad && SDL_GetGamepadID(pad)==id,Str("hotplug open ")+name);
            return id;
        };
        auto pressKey=[&](SDL_Scancode scancode,SDL_Keycode keycode){
            SDL_Event event{};
            event.type=SDL_EVENT_KEY_DOWN;
            event.key.windowID=SDL_GetWindowID(win);
            event.key.scancode=scancode;
            event.key.key=keycode;
            event.key.repeat=false;
            SDL_PushEvent(&event);
        };
        // Fresh device presets, then remap only the device that is in use.
        for(const char* family:deviceFamilies)layouts[family]=defaultLayout();
        activeDevice="keyboard";
        applyLayout(layouts["keyboard"]);
        detectedInput.clear();
        keys[0]=SDL_SCANCODE_K;dead=15;store();
        auto xbox=attachPad(0x045E,"Xbox Wireless Controller");
        check(activeDevice=="xbox","xbox hotplug detection");
        check(deviceName().find("Xbox")!=Str::npos,"xbox device name");
        check(keys==defaultKeys && dead==22,"xbox preset defaults loaded");
        check(keys[fastAction]==SDL_SCANCODE_F3 && keys[rewindAction]==SDL_SCANCODE_F2 &&
              buttons[fastAction]==101 && buttons[rewindAction]==100,"xbox preset speed defaults");
        auto* xboxStick=SDL_GetGamepadJoystick(pad);
        // Default Xbox triggers: R2 fast-forward, L2 rewind, using codes 101/100.
        SDL_SetJoystickVirtualAxis(xboxStick,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,32767);
        SDL_UpdateJoysticks();events();
        check(bindingDown(fastAction,false) && playRate()==2,"xbox R2 default fast-forward");
        SDL_SetJoystickVirtualAxis(xboxStick,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,-32768);
        SDL_SetJoystickVirtualAxis(xboxStick,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,32767);
        SDL_UpdateJoysticks();events();
        check(bindingDown(rewindAction,false) && playRate()==-1,"xbox L2 default rewind");
        SDL_SetJoystickVirtualAxis(xboxStick,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,-32768);
        SDL_UpdateJoysticks();events();
        check(playRate()==1,"xbox trigger release returns to normal speed");
        captureControls("generated/ui-controls-xbox.bmp");
        capture=0;detectedInput.clear();
        SDL_SetJoystickVirtualButton(xboxStick,SDL_GAMEPAD_BUTTON_SOUTH,true);
        SDL_UpdateJoysticks();events();
        check(capture<0 && buttons[0]==SDL_GAMEPAD_BUTTON_SOUTH,"xbox capture assignment");
        check(detectedInput=="Detectado: Botão A (Xbox)","xbox detected label: "+detectedInput);
        check((input()&masks[0])==masks[0],"xbox remapped input mask");
        SDL_SetJoystickVirtualButton(xboxStick,SDL_GAMEPAD_BUTTON_SOUTH,false);
        SDL_UpdateJoysticks();events();
        // Remap Acelerar to RB and Rebobinar to LB, then recapture L2 through
        // the trigger path so triggers remain supported for the new actions.
        capture=fastAction;detectedInput.clear();
        SDL_SetJoystickVirtualButton(xboxStick,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,true);
        SDL_UpdateJoysticks();events();
        check(capture<0 && buttons[fastAction]==SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,"xbox fast capture");
        check(detectedInput=="Detectado: Botão RB (Xbox)","xbox fast detected label: "+detectedInput);
        SDL_SetJoystickVirtualButton(xboxStick,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,false);
        SDL_UpdateJoysticks();events();
        SDL_SetJoystickVirtualButton(xboxStick,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,true);
        SDL_UpdateJoysticks();events();
        check(playRate()==2,"xbox remapped RB fast-forward");
        SDL_SetJoystickVirtualButton(xboxStick,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,false);
        SDL_UpdateJoysticks();events();
        SDL_SetJoystickVirtualAxis(xboxStick,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,32767);
        SDL_UpdateJoysticks();events();
        check(playRate()==1,"xbox old R2 no longer fast-forwards");
        SDL_SetJoystickVirtualAxis(xboxStick,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,-32768);
        SDL_UpdateJoysticks();events();
        capture=rewindAction;detectedInput.clear();
        SDL_SetJoystickVirtualButton(xboxStick,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,true);
        SDL_UpdateJoysticks();events();
        check(capture<0 && buttons[rewindAction]==SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,"xbox rewind capture");
        check(detectedInput=="Detectado: Botão LB (Xbox)","xbox rewind detected label: "+detectedInput);
        SDL_SetJoystickVirtualButton(xboxStick,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,false);
        SDL_UpdateJoysticks();events();
        capture=rewindAction;detectedInput.clear();
        SDL_SetJoystickVirtualAxis(xboxStick,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,30000);
        SDL_UpdateJoysticks();events();
        check(capture<0 && buttons[rewindAction]==100,"xbox rewind trigger capture");
        check(detectedInput=="Detectado: Botão LT (Xbox)","xbox rewind trigger detected label: "+detectedInput);
        SDL_SetJoystickVirtualAxis(xboxStick,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,-32768);
        SDL_UpdateJoysticks();events();
        captureControls("generated/ui-controls-xbox-remap.bmp");
        store();
        pressKey(SDL_SCANCODE_Z,SDLK_Z);events();
        check(activeDevice=="keyboard" && keys[0]==SDL_SCANCODE_K && dead==15,
              "keyboard preset returns on keyboard input");
        check(keys[fastAction]==SDL_SCANCODE_F3 && keys[rewindAction]==SDL_SCANCODE_F2,
              "keyboard speed defaults return with keyboard");
        check(layouts["xbox"]["buttons"][0].get<int>()==SDL_GAMEPAD_BUTTON_SOUTH,"xbox preset kept");
        check(layouts["xbox"]["buttons"][fastAction].get<int>()==SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER &&
              layouts["xbox"]["buttons"][rewindAction].get<int>()==100,"xbox speed remap kept");
        // Keyboard capture during keyboard use only edits the keyboard preset.
        capture=2;detectedInput.clear();
        pressKey(SDL_SCANCODE_C,SDLK_C);events();
        check(capture<0 && keys[2]==SDL_SCANCODE_C,"keyboard capture assignment");
        check(detectedInput=="Detectado: Tecla C","keyboard detected label: "+detectedInput);
        captureControls("generated/ui-controls-keyboard.bmp");
        capture=fastAction;detectedInput.clear();
        pressKey(SDL_SCANCODE_G,SDLK_G);events();
        check(capture<0 && keys[fastAction]==SDL_SCANCODE_G,"keyboard fast capture");
        check(detectedInput=="Detectado: Tecla G","keyboard fast detected label: "+detectedInput);
        capture=rewindAction;detectedInput.clear();
        pressKey(SDL_SCANCODE_H,SDLK_H);events();
        check(capture<0 && keys[rewindAction]==SDL_SCANCODE_H,"keyboard rewind capture");
        check(detectedInput=="Detectado: Tecla H","keyboard rewind detected label: "+detectedInput);
        capture=13;
        captureControls("generated/ui-controls-capture.bmp");
        capture=-1;
        store();
        SDL_DetachVirtualJoystick(xbox);events();
        check(!pad && activeDevice=="keyboard","xbox unplug returns to keyboard");
        auto ps=attachPad(0x054C,"DualSense Wireless Controller");
        check(activeDevice=="playstation","playstation hotplug detection");
        check(buttons==defaultButtons,"playstation preset defaults loaded");
        check(padLabel(buttons[fastAction],activeDevice)=="Botão R2 (PlayStation)" &&
              padLabel(buttons[rewindAction],activeDevice)=="Botão L2 (PlayStation)",
              "playstation R2/L2 labels");
        auto* psStick=SDL_GetGamepadJoystick(pad);
        capture=1;
        SDL_SetJoystickVirtualButton(psStick,SDL_GAMEPAD_BUTTON_WEST,true);
        SDL_UpdateJoysticks();events();
        check(capture<0 && buttons[1]==SDL_GAMEPAD_BUTTON_WEST,"playstation capture assignment");
        check(detectedInput=="Detectado: Botão □ (PlayStation)","playstation detected label: "+detectedInput);
        store();
        SDL_SetJoystickVirtualButton(psStick,SDL_GAMEPAD_BUTTON_WEST,false);
        SDL_UpdateJoysticks();events();
        SDL_DetachVirtualJoystick(ps);events();
        check(!pad && activeDevice=="keyboard","playstation unplug returns to keyboard");
        auto nin=attachPad(0x057E,"Nintendo Switch Pro Controller");
        check(activeDevice=="nintendo","nintendo hotplug detection");
        check(buttons==defaultButtons,"nintendo preset defaults loaded");
        check(padLabel(buttons[fastAction],activeDevice)=="Botão ZR (Nintendo)" &&
              padLabel(buttons[rewindAction],activeDevice)=="Botão ZL (Nintendo)",
              "nintendo ZR/ZL labels");
        auto* ninStick=SDL_GetGamepadJoystick(pad);
        capture=3;detectedInput.clear();
        SDL_SetJoystickVirtualButton(ninStick,SDL_GAMEPAD_BUTTON_EAST,true);
        SDL_UpdateJoysticks();events();
        check(capture<0 && buttons[3]==SDL_GAMEPAD_BUTTON_EAST,"nintendo capture assignment");
        check(detectedInput=="Detectado: Botão A (Nintendo)","nintendo detected label: "+detectedInput);
        store();
        SDL_SetJoystickVirtualButton(ninStick,SDL_GAMEPAD_BUTTON_EAST,false);
        SDL_UpdateJoysticks();events();
        SDL_DetachVirtualJoystick(nin);events();
        check(!pad && activeDevice=="keyboard","nintendo unplug returns to keyboard");
        // Reload from the real launcher.json: every device kept its own preset.
        check(command("init"),"reload controls");
        cfg=state["config"];
        loadControls(cfg);
        check(layouts.size()==5,"five device presets persisted");
        check(layouts["keyboard"]["keys"][0].get<int>()==SDL_SCANCODE_K &&
              layouts["keyboard"]["keys"][2].get<int>()==SDL_SCANCODE_C &&
              layouts["keyboard"]["keys"][fastAction].get<int>()==SDL_SCANCODE_G &&
              layouts["keyboard"]["keys"][rewindAction].get<int>()==SDL_SCANCODE_H &&
              layouts["keyboard"]["dead"].get<int>()==15,"keyboard preset persisted");
        check(layouts["xbox"]["buttons"][0].get<int>()==SDL_GAMEPAD_BUTTON_SOUTH &&
              layouts["xbox"]["buttons"][fastAction].get<int>()==SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER &&
              layouts["xbox"]["buttons"][rewindAction].get<int>()==100,"xbox preset persisted");
        check(layouts["playstation"]["buttons"][1].get<int>()==SDL_GAMEPAD_BUTTON_WEST,
              "playstation preset persisted");
        check(layouts["nintendo"]["buttons"][3].get<int>()==SDL_GAMEPAD_BUTTON_EAST,
              "nintendo preset persisted");
        restore();
        store();
        lang=savedLang;
        std::cout<<"PASS per-device presets, hotplug detection and readable capture labels\n";
    }
