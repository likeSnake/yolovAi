#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>

#include <algorithm>
#include <shellapi.h>

#include "imgui/imgui.h"
#include <imgui_internal.h>

#include "sunone_aimbot_2.h"
#include "overlay/config_dirty.h"
#include "overlay/ui_sections.h"
#include "include/other_tools.h"
#include "kmbox_net/picture.h"

std::string ghub_version = get_ghub_version();

int prev_fovX = config.fovX;
int prev_fovY = config.fovY;
float prev_minSpeedMultiplier = config.minSpeedMultiplier;
float prev_maxSpeedMultiplier = config.maxSpeedMultiplier;
float prev_predictionInterval = config.predictionInterval;
float prev_snapRadius = config.snapRadius;
float prev_nearRadius = config.nearRadius;
float prev_speedCurveExponent = config.speedCurveExponent;
float prev_snapBoostFactor = config.snapBoostFactor;

bool  prev_wind_mouse_enabled = config.wind_mouse_enabled;
float prev_wind_G = config.wind_G;
float prev_wind_W = config.wind_W;
float prev_wind_M = config.wind_M;
float prev_wind_D = config.wind_D;

bool  prev_human_mouse_enabled = config.human_mouse_enabled;
float prev_human_reaction_base_ms = config.human_reaction_base_ms;
float prev_human_reaction_jitter_ms = config.human_reaction_jitter_ms;
float prev_human_step_interval_ms = config.human_step_interval_ms;
float prev_human_step_jitter_ms = config.human_step_jitter_ms;
float prev_human_burst_min_ms = config.human_burst_min_ms;
float prev_human_burst_max_ms = config.human_burst_max_ms;
float prev_human_curve_strength = config.human_curve_strength;
float prev_human_overshoot_probability = config.human_overshoot_probability;
float prev_human_overshoot_ratio = config.human_overshoot_ratio;

bool prev_auto_shoot = config.auto_shoot;
float prev_bScope_multiplier = config.bScope_multiplier;
int prev_auto_shoot_delay_index = config.auto_shoot_delay_index;
float prev_auto_shoot_first_delay_ms = config.auto_shoot_first_delay_ms;
float prev_auto_shoot_hold_ms = config.auto_shoot_hold_ms;
float prev_auto_shoot_interval_ms = config.auto_shoot_interval_ms;
bool prev_auto_quick_stop = config.auto_quick_stop;

void draw_mouse()
{
    if (OverlayUI::BeginSection("视野范围", "mouse_section_fov"))
    {
        ImGui::SliderInt("水平 FOV", &config.fovX, 10, 120);
        ImGui::SliderInt("垂直 FOV", &config.fovY, 10, 120);
        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("速度倍率", "mouse_section_speed_multiplier"))
    {
        ImGui::SliderFloat("最小速度倍率", &config.minSpeedMultiplier, 0.1f, 5.0f, "%.1f");
        ImGui::SliderFloat("最大速度倍率", &config.maxSpeedMultiplier, 0.1f, 5.0f, "%.1f");
        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("预测", "mouse_section_prediction"))
    {
        ImGui::SliderFloat("预测间隔", &config.predictionInterval, 0.00f, 0.5f, "%.2f");
        if (config.predictionInterval == 0.00f)
        {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(255, 0, 0, 255), "-> 已禁用");
        }

        const bool predictionEnabled = (config.predictionInterval > 0.0f);
        if (!predictionEnabled)
        {
            ImGui::BeginDisabled();
        }
        
        if (ImGui::SliderInt("未来位置点数", &config.prediction_futurePositions, 1, 40))
        {
            OverlayConfig_MarkDirty();
            input_method_changed.store(true);
        }
        
        ImGui::SameLine();
        if (ImGui::Checkbox("绘制##draw_future_positions_button", &config.draw_futurePositions))
        {
            OverlayConfig_MarkDirty();
        }
        
        if (!predictionEnabled)
        {
            ImGui::EndDisabled();
            ImGui::TextDisabled("将预测间隔设为大于 0 后才能编辑本区域。\n");
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("目标修正", "mouse_section_target_correction"))
    {
        ImGui::SliderFloat("吸附半径", &config.snapRadius, 0.1f, 5.0f, "%.1f");
        ImGui::SliderFloat("近距半径", &config.nearRadius, 1.0f, 40.0f, "%.1f");
        ImGui::SliderFloat("速度曲线指数", &config.speedCurveExponent, 0.1f, 10.0f, "%.1f");
        ImGui::SliderFloat("吸附增强系数", &config.snapBoostFactor, 0.01f, 4.00f, "%.2f");
        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("游戏配置", "mouse_section_game_profile"))
    {
        std::vector<std::string> profile_names;
        for (const auto& kv : config.game_profiles)
            profile_names.push_back(kv.first);

        static int selected_index = 0;
        for (size_t i = 0; i < profile_names.size(); ++i)
        {
            if (profile_names[i] == config.active_game)
            {
                selected_index = static_cast<int>(i);
                break;
            }
        }

        std::vector<const char*> profile_items;
        for (const auto& name : profile_names)
            profile_items.push_back(name.c_str());

        if (ImGui::Combo("当前游戏配置", &selected_index, profile_items.data(), static_cast<int>(profile_items.size())))
        {
            config.active_game = profile_names[selected_index];
            OverlayConfig_MarkDirty();
            globalMouseThread->updateConfig(
                config.detection_resolution,
                config.fovX,
                config.fovY,
                config.minSpeedMultiplier,
                config.maxSpeedMultiplier,
                config.predictionInterval,
                config.auto_shoot,
                config.bScope_multiplier,
                config.auto_shoot_delay_index,
                config.auto_shoot_first_delay_ms,
                config.auto_shoot_hold_ms,
                config.auto_shoot_interval_ms,
                config.auto_quick_stop
            );
            input_method_changed.store(true);
        }

        const auto& gp = config.currentProfile();

        ImGui::Text("当前配置：%s", gp.name.c_str());
        ImGui::Text("灵敏度：%.4f", gp.sens);
        ImGui::Text("Yaw：%.4f", gp.yaw);
        ImGui::Text("Pitch：%.4f", gp.pitch);
        ImGui::Text("FOV 缩放：%s", gp.fovScaled ? "是" : "否");
        ImGui::Text("单帧最大移动：%d px", gp.maxFrameMovePx);

        Config::GameProfile& modifiable = config.game_profiles[gp.name];
        int maxFrameMovePx = modifiable.maxFrameMovePx;
        if (ImGui::SliderInt("单帧最大移动像素", &maxFrameMovePx, Config::kMinFrameMovePx, Config::kMaxFrameMovePx))
        {
            modifiable.maxFrameMovePx = maxFrameMovePx;
            OverlayConfig_MarkDirty();
        }

        if (gp.name != "UNIFIED")
        {
            bool changed = false;

            float sens_f = static_cast<float>(modifiable.sens);
            float yaw_f = static_cast<float>(modifiable.yaw);
            float pitch_f = static_cast<float>(modifiable.pitch);
            float baseFOV_f = static_cast<float>(modifiable.baseFOV);

            changed |= ImGui::SliderFloat("灵敏度", &sens_f, 0.001f, 10.0f, "%.4f");
            changed |= ImGui::SliderFloat("Yaw", &yaw_f, 0.001f, 0.1f, "%.4f");
            changed |= ImGui::SliderFloat("Pitch", &pitch_f, 0.001f, 0.1f, "%.4f");

            changed |= ImGui::Checkbox("FOV 缩放", &modifiable.fovScaled);
            if (modifiable.fovScaled)
            {
                changed |= ImGui::SliderFloat("基础 FOV", &baseFOV_f, 10.0f, 180.0f, "%.1f");
            }

            if (changed)
            {
                modifiable.sens = static_cast<double>(sens_f);
                modifiable.yaw = static_cast<double>(yaw_f);

                if (gp.pitch == 0.0 || !gp.fovScaled)
                    modifiable.pitch = modifiable.yaw;
                else
                    modifiable.pitch = static_cast<double>(pitch_f);

                modifiable.baseFOV = static_cast<double>(baseFOV_f);

                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("配置管理", "mouse_section_manage_profiles"))
    {
        static char new_profile_name[64] = "";
        ImGui::InputText("新配置名称", new_profile_name, sizeof(new_profile_name));
        ImGui::SameLine();
        if (ImGui::Button("添加配置"))
        {
            std::string name = std::string(new_profile_name);
            if (!name.empty() && config.game_profiles.count(name) == 0)
            {
                Config::GameProfile gp;
                gp.name = name;
                gp.sens = 1.0;
                gp.yaw = 0.022;
                gp.pitch = 0.022;
                gp.fovScaled = false;
                gp.baseFOV = 90.0;
                gp.maxFrameMovePx = Config::kMaxFrameMovePx;
                config.game_profiles[name] = gp;
                config.active_game = name;
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
                new_profile_name[0] = '\0'; // clear
            }
        }

        const auto& gp = config.currentProfile();
        if (gp.name != "UNIFIED")
        {
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(200, 50, 50, 255));
            if (ImGui::Button("删除当前配置"))
            {
                config.game_profiles.erase(gp.name);
                if (!config.game_profiles.empty())
                    config.active_game = config.game_profiles.begin()->first;
                else
                    config.active_game = "UNIFIED";

                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }
            ImGui::PopStyleColor();
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("简易压枪", "mouse_section_easy_no_recoil"))
    {
        ImGui::Checkbox("启用简易压枪", &config.easynorecoil);
        if (!config.easynorecoil)
        {
            ImGui::BeginDisabled();
        }

        ImGui::SliderFloat("压枪强度", &config.easynorecoilstrength, 0.1f, 500.0f, "%.1f");
        ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "左右方向键：每次调整 10 点压枪强度");

        if (config.easynorecoilstrength >= 100.0f)
        {
            ImGui::TextColored(ImVec4(255, 255, 0, 255), "警告：过高的压枪强度可能更容易被检测。\n");
        }

        if (!config.easynorecoil)
        {
            ImGui::EndDisabled();
            ImGui::TextDisabled("启用简易压枪后才能编辑这些设置。\n");
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("自动射击", "mouse_section_auto_shoot"))
    {
        ImGui::Checkbox("启用自动射击", &config.auto_shoot);
        if (!config.auto_shoot)
        {
            ImGui::BeginDisabled();
        }

        ImGui::SliderFloat("bScope 倍率", &config.bScope_multiplier, 0.5f, 2.0f, "%.1f");
        ImGui::SliderInt("延迟开火指数", &config.auto_shoot_delay_index, Config::kMinAutoShootDelayIndex, Config::kMaxAutoShootDelayIndex);
        ImGui::SliderFloat("首发延时 (ms)", &config.auto_shoot_first_delay_ms, 0.0f, 1000.0f, "%.0f");
        ImGui::SliderFloat("开火时长 (ms)", &config.auto_shoot_hold_ms, 0.0f, 1000.0f, "%.0f");
        ImGui::SliderFloat("开火间隔 (ms)", &config.auto_shoot_interval_ms, 0.0f, 1000.0f, "%.0f");
        ImGui::Checkbox("自动急停", &config.auto_quick_stop);
        ImGui::TextDisabled("开火时长 = 0 时保持旧版持续按住逻辑。");

        if (!config.auto_shoot)
        {
            ImGui::EndDisabled();
            ImGui::TextDisabled("启用自动射击后才能编辑这些设置。\n");
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("风力鼠标", "mouse_section_wind_mouse"))
    {
        if (ImGui::Checkbox("启用 WindMouse", &config.wind_mouse_enabled))
        {
            OverlayConfig_MarkDirty();
            input_method_changed.store(true);
        }

        if (!config.wind_mouse_enabled)
        {
            ImGui::BeginDisabled();
        }

        if (ImGui::SliderFloat("重力强度", &config.wind_G, 4.00f, 40.00f, "%.2f"))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderFloat("风力波动", &config.wind_W, 1.00f, 40.00f, "%.2f"))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderFloat("最大步长（速度裁剪）", &config.wind_M, 1.00f, 40.00f, "%.2f"))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderFloat("行为切换距离", &config.wind_D, 1.00f, 40.00f, "%.2f"))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::Button("恢复 WindMouse 默认设置"))
        {
            config.wind_G = 18.0f;
            config.wind_W = 15.0f;
            config.wind_M = 10.0f;
            config.wind_D = 8.0f;
            OverlayConfig_MarkDirty();
        }

        if (!config.wind_mouse_enabled)
        {
            ImGui::EndDisabled();
            ImGui::TextDisabled("启用 WindMouse 后才能编辑这些设置。\n");
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("人手移动", "mouse_section_human_mouse"))
    {
        if (ImGui::Checkbox("启用人手移动", &config.human_mouse_enabled))
        {
            OverlayConfig_MarkDirty();
            input_method_changed.store(true);
        }

        if (!config.human_mouse_enabled)
        {
            ImGui::BeginDisabled();
        }

        bool humanChanged = false;
        humanChanged |= ImGui::SliderFloat("起手反应基准（ms）", &config.human_reaction_base_ms, 0.0f, 250.0f, "%.0f");
        humanChanged |= ImGui::SliderFloat("起手反应抖动（ms）", &config.human_reaction_jitter_ms, 0.0f, 120.0f, "%.0f");
        humanChanged |= ImGui::SliderFloat("步进间隔（ms）", &config.human_step_interval_ms, 1.0f, 20.0f, "%.1f");
        humanChanged |= ImGui::SliderFloat("步进抖动（ms）", &config.human_step_jitter_ms, 0.0f, 8.0f, "%.1f");
        humanChanged |= ImGui::SliderFloat("短时规划最短时长（ms）", &config.human_burst_min_ms, 4.0f, 60.0f, "%.0f");
        humanChanged |= ImGui::SliderFloat("短时规划最长时长（ms）", &config.human_burst_max_ms, 8.0f, 120.0f, "%.0f");
        humanChanged |= ImGui::SliderFloat("轨迹弯曲强度", &config.human_curve_strength, 0.0f, 0.40f, "%.2f");
        humanChanged |= ImGui::SliderFloat("过冲概率", &config.human_overshoot_probability, 0.0f, 0.60f, "%.2f");
        humanChanged |= ImGui::SliderFloat("过冲比例", &config.human_overshoot_ratio, 0.0f, 0.25f, "%.2f");

        config.human_burst_max_ms = std::max(config.human_burst_max_ms, config.human_burst_min_ms + 1.0f);

        if (humanChanged)
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::Button("恢复人手移动默认设置"))
        {
            config.human_reaction_base_ms = 120.0f;
            config.human_reaction_jitter_ms = 35.0f;
            config.human_step_interval_ms = 8.0f;
            config.human_step_jitter_ms = 2.5f;
            config.human_burst_min_ms = 18.0f;
            config.human_burst_max_ms = 46.0f;
            config.human_curve_strength = 0.18f;
            config.human_overshoot_probability = 0.20f;
            config.human_overshoot_ratio = 0.06f;
            OverlayConfig_MarkDirty();
        }

        if (!config.human_mouse_enabled)
        {
            ImGui::EndDisabled();
            ImGui::TextDisabled("启用人手移动后才能编辑这些设置。\n");
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("输入方式", "mouse_section_input_method"))
    {
        std::vector<std::string> input_methods = { "WIN32", "GHUB", "ARDUINO", "KMBOX_NET", "KMBOX_A", "MAKCU" };
        std::vector<const char*> method_items = {
            "Win32 标准输入",
            "GHub",
            "Arduino",
            "KMBOX 网络版",
            "KMBOX A",
            "Makcu"
        };

        int input_method_index = 0;
        for (size_t i = 0; i < input_methods.size(); ++i)
        {
            if (input_methods[i] == config.input_method)
            {
                input_method_index = static_cast<int>(i);
                break;
            }
        }

        if (ImGui::Combo("鼠标输入方式", &input_method_index, method_items.data(), static_cast<int>(method_items.size())))
        {
            std::string new_input_method = input_methods[input_method_index];

            if (new_input_method != config.input_method)
            {
                config.input_method = new_input_method;
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }
        }

        const std::string inputWarning = GetInputWarning();
        if (!inputWarning.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.27f, 1.0f), "警告");
            ImGui::TextWrapped("%s", inputWarning.c_str());
        }

        if (config.input_method == "ARDUINO")
        {
            if (arduinoSerial)
            {
                if (arduinoSerial->isOpen())
                {
                    ImGui::TextColored(ImVec4(0, 255, 0, 255), "Arduino 已连接");
                }
                else
                {
                    ImGui::TextColored(ImVec4(255, 0, 0, 255), "Arduino 未连接");
                }
            }

            std::vector<std::string> port_list;
            for (int i = 1; i <= 30; ++i)
            {
                port_list.push_back("COM" + std::to_string(i));
            }

            std::vector<const char*> port_items;
            port_items.reserve(port_list.size());
            for (const auto& port : port_list)
            {
                port_items.push_back(port.c_str());
            }

            int port_index = 0;
            for (size_t i = 0; i < port_list.size(); ++i)
            {
                if (port_list[i] == config.arduino_port)
                {
                    port_index = static_cast<int>(i);
                    break;
                }
            }

            if (ImGui::Combo("Arduino 端口", &port_index, port_items.data(), static_cast<int>(port_items.size())))
            {
                config.arduino_port = port_list[port_index];
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }

            std::vector<int> baud_rate_list = { 9600, 19200, 38400, 57600, 115200 };
            std::vector<std::string> baud_rate_str_list;
            for (const auto& rate : baud_rate_list)
            {
                baud_rate_str_list.push_back(std::to_string(rate));
            }

            std::vector<const char*> baud_rate_items;
            baud_rate_items.reserve(baud_rate_str_list.size());
            for (const auto& rate_str : baud_rate_str_list)
            {
                baud_rate_items.push_back(rate_str.c_str());
            }

            int baud_rate_index = 0;
            for (size_t i = 0; i < baud_rate_list.size(); ++i)
            {
                if (baud_rate_list[i] == config.arduino_baudrate)
                {
                    baud_rate_index = static_cast<int>(i);
                    break;
                }
            }

            if (ImGui::Combo("Arduino 波特率", &baud_rate_index, baud_rate_items.data(), static_cast<int>(baud_rate_items.size())))
            {
                config.arduino_baudrate = baud_rate_list[baud_rate_index];
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }

            if (ImGui::Checkbox("Arduino 16 位鼠标", &config.arduino_16_bit_mouse))
            {
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }
            if (ImGui::Checkbox("Arduino 启用按键", &config.arduino_enable_keys))
            {
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }
        }
        else if (config.input_method == "GHUB")
        {
            if (ghub_version == "13.1.4")
            {
                std::string ghub_version_label = "已安装正确版本的 GHub：" + ghub_version;
                ImGui::Text(ghub_version_label.c_str());
            }
            else
            {
                ImGui::Text("当前安装的 GHub 版本不正确，或未使用默认安装路径。\n默认路径：C:\\Program Files\\LGHUB");
                if (ImGui::Button("GHub 文档"))
                {
                    ShellExecute(0, 0, L"https://github.com/SunOner/sunone_aimbot_2/blob/main/docs/guides.md#g-hub-input-method", 0, 0, SW_SHOW);
                }
            }

            ImGui::TextColored(ImVec4(255, 0, 0, 255), "请自行承担风险，该方式在部分游戏中可能被检测。\n");
        }
        else if (config.input_method == "WIN32")
        {
            ImGui::TextColored(ImVec4(255, 255, 255, 255), "这是标准 Win32 鼠标输入方式，在大多数游戏中可能无法工作。建议使用 GHUB 或 Arduino。\n");
            ImGui::TextColored(ImVec4(255, 0, 0, 255), "请自行承担风险，该方式在部分游戏中可能被检测。\n");
        }
        else if (config.input_method == "KMBOX_NET")
        {
            static char ip[32] = "";
            static char port[8] = "";
            static char uuid[16] = "";
            static std::string last_ip;
            static std::string last_port;
            static std::string last_uuid;

            if (last_ip != config.kmbox_net_ip || last_port != config.kmbox_net_port || last_uuid != config.kmbox_net_uuid)
            {
                strncpy(ip, config.kmbox_net_ip.c_str(), sizeof(ip));
                strncpy(port, config.kmbox_net_port.c_str(), sizeof(port));
                strncpy(uuid, config.kmbox_net_uuid.c_str(), sizeof(uuid));
                ip[sizeof(ip) - 1] = '\0';
                port[sizeof(port) - 1] = '\0';
                uuid[sizeof(uuid) - 1] = '\0';
                last_ip = config.kmbox_net_ip;
                last_port = config.kmbox_net_port;
                last_uuid = config.kmbox_net_uuid;
            }

            ImGui::Separator();
            ImGui::TextDisabled("KMBOX_NET 连接参数");
            ImGui::InputText("IP 地址", ip, sizeof(ip));
            ImGui::InputText("端口", port, sizeof(port));
            ImGui::InputText("UUID", uuid, sizeof(uuid));

            if (ImGui::Button("保存并重连"))
            {
                config.kmbox_net_ip = ip;
                config.kmbox_net_port = port;
                config.kmbox_net_uuid = uuid;
                last_ip = config.kmbox_net_ip;
                last_port = config.kmbox_net_port;
                last_uuid = config.kmbox_net_uuid;
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }

            if (kmboxNetSerial && kmboxNetSerial->isOpen())
            {
                ImGui::TextColored(ImVec4(0, 255, 0, 255), "KMBOX_NET 已连接");
            }
            else
            {
                ImGui::TextColored(ImVec4(255, 0, 0, 255), "KMBOX_NET 未连接");
            }

            if (ImGui::Button("重启盒子"))
            {
                if (kmboxNetSerial)
                {
                    kmboxNetSerial->reboot();
                }
            }

            if (ImGui::Button("更换 KMBOX 图片"))
            {
                if (kmboxNetSerial)
                {
                    kmboxNetSerial->lcdColor(0);
                    kmboxNetSerial->lcdPicture(gImage_128x160);
                }
            }
        }
        else if (config.input_method == "KMBOX_A")
        {
            static char pidvid[32] = "";
            static std::string last_pidvid;

            if (last_pidvid != config.kmbox_a_pidvid)
            {
                strncpy(pidvid, config.kmbox_a_pidvid.c_str(), sizeof(pidvid));
                pidvid[sizeof(pidvid) - 1] = '\0';
                last_pidvid = config.kmbox_a_pidvid;
            }

            ImGui::Separator();
            ImGui::TextDisabled("KMBOX_A 连接参数");
            ImGui::InputText("PIDVID", pidvid, sizeof(pidvid));
            ImGui::TextDisabled("格式：PPPPVVVV（单字段）");

            if (ImGui::Button("保存并重连##kmbox_a"))
            {
                config.kmbox_a_pidvid = pidvid;
                last_pidvid = config.kmbox_a_pidvid;
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }

            if (kmboxASerial && kmboxASerial->isOpen())
            {
                ImGui::TextColored(ImVec4(0, 255, 0, 255), "KMBOX_A 已连接");
            }
            else
            {
                ImGui::TextColored(ImVec4(255, 0, 0, 255), "KMBOX_A 未连接");
            }
        }
        else if (config.input_method == "MAKCU")
        {
            std::vector<std::string> port_list;
            for (int i = 1; i <= 30; ++i)
            {
                port_list.push_back("COM" + std::to_string(i));
            }

            std::vector<const char*> port_items;
            port_items.reserve(port_list.size());
            for (const auto& port : port_list)
            {
                port_items.push_back(port.c_str());
            }

            int port_index = 0;
            for (size_t i = 0; i < port_list.size(); ++i)
            {
                if (port_list[i] == config.makcu_port)
                {
                    port_index = static_cast<int>(i);
                    break;
                }
            }

            if (ImGui::Combo("Makcu 端口", &port_index, port_items.data(), static_cast<int>(port_items.size())))
            {
                config.makcu_port = port_list[port_index];
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }

            std::vector<int> baud_list = { 9600, 19200, 38400, 57600, 115200 };
            std::vector<std::string> baud_str_list;
            for (int b : baud_list) baud_str_list.push_back(std::to_string(b));

            std::vector<const char*> baud_items;
            baud_items.reserve(baud_list.size());
            for (const auto& baud : baud_str_list)
            {
                baud_items.push_back(baud.c_str());
            }

            int baud_index = 0;
            for (size_t i = 0; i < baud_list.size(); ++i)
            {
                if (baud_list[i] == config.makcu_baudrate)
                {
                    baud_index = static_cast<int>(i);
                    break;
                }
            }

            if (ImGui::Combo("Makcu 波特率", &baud_index, baud_items.data(), static_cast<int>(baud_items.size())))
            {
                config.makcu_baudrate = baud_list[baud_index];
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }

            if (makcuSerial && makcuSerial->isOpen())
            {
                ImGui::TextColored(ImVec4(0, 255, 0, 255), "Makcu 已连接");
            }
            else
            {
                ImGui::TextColored(ImVec4(255, 0, 0, 255), "Makcu 未连接");
            }
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("提示", "mouse_section_warning"))
    {
        ImGui::TextColored(ImVec4(255, 255, 255, 100), "打开界面时请勿测试射击和瞄准功能。\n");
        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("Moving Target Assist", "mouse_section_moving_target_assist"))
    {
        if (ImGui::Checkbox("Enable Moving Target Assist", &config.moving_target_assist_enabled))
        {
            OverlayConfig_MarkDirty();
        }

        ImGui::TextDisabled("Toggle moving-target prediction, short miss retention, and dynamic chase gain.");
        OverlayUI::EndSection();
    }

    if (prev_fovX != config.fovX ||
        prev_fovY != config.fovY ||
        prev_minSpeedMultiplier != config.minSpeedMultiplier ||
        prev_maxSpeedMultiplier != config.maxSpeedMultiplier ||
        prev_predictionInterval != config.predictionInterval ||
        prev_snapRadius != config.snapRadius ||
        prev_nearRadius != config.nearRadius ||
        prev_speedCurveExponent != config.speedCurveExponent ||
        prev_snapBoostFactor != config.snapBoostFactor)
    {
        prev_fovX = config.fovX;
        prev_fovY = config.fovY;
        prev_minSpeedMultiplier = config.minSpeedMultiplier;
        prev_maxSpeedMultiplier = config.maxSpeedMultiplier;
        prev_predictionInterval = config.predictionInterval;
        prev_snapRadius = config.snapRadius;
        prev_nearRadius = config.nearRadius;
        prev_speedCurveExponent = config.speedCurveExponent;
        prev_snapBoostFactor = config.snapBoostFactor;

        globalMouseThread->updateConfig(
            config.detection_resolution,
            config.fovX,
            config.fovY,
            config.minSpeedMultiplier,
            config.maxSpeedMultiplier,
            config.predictionInterval,
            config.auto_shoot,
            config.bScope_multiplier,
            config.auto_shoot_delay_index,
            config.auto_shoot_first_delay_ms,
            config.auto_shoot_hold_ms,
            config.auto_shoot_interval_ms,
            config.auto_quick_stop);

        OverlayConfig_MarkDirty();
    }

    if (prev_wind_mouse_enabled != config.wind_mouse_enabled ||
        prev_wind_G != config.wind_G ||
        prev_wind_W != config.wind_W ||
        prev_wind_M != config.wind_M ||
        prev_wind_D != config.wind_D)
    {
        prev_wind_mouse_enabled = config.wind_mouse_enabled;
        prev_wind_G = config.wind_G;
        prev_wind_W = config.wind_W;
        prev_wind_M = config.wind_M;
        prev_wind_D = config.wind_D;

        globalMouseThread->updateConfig(
            config.detection_resolution,
            config.fovX,
            config.fovY,
            config.minSpeedMultiplier,
            config.maxSpeedMultiplier,
            config.predictionInterval,
            config.auto_shoot,
            config.bScope_multiplier,
            config.auto_shoot_delay_index,
            config.auto_shoot_first_delay_ms,
            config.auto_shoot_hold_ms,
            config.auto_shoot_interval_ms,
            config.auto_quick_stop);

        OverlayConfig_MarkDirty();
    }

    if (prev_human_mouse_enabled != config.human_mouse_enabled ||
        prev_human_reaction_base_ms != config.human_reaction_base_ms ||
        prev_human_reaction_jitter_ms != config.human_reaction_jitter_ms ||
        prev_human_step_interval_ms != config.human_step_interval_ms ||
        prev_human_step_jitter_ms != config.human_step_jitter_ms ||
        prev_human_burst_min_ms != config.human_burst_min_ms ||
        prev_human_burst_max_ms != config.human_burst_max_ms ||
        prev_human_curve_strength != config.human_curve_strength ||
        prev_human_overshoot_probability != config.human_overshoot_probability ||
        prev_human_overshoot_ratio != config.human_overshoot_ratio)
    {
        prev_human_mouse_enabled = config.human_mouse_enabled;
        prev_human_reaction_base_ms = config.human_reaction_base_ms;
        prev_human_reaction_jitter_ms = config.human_reaction_jitter_ms;
        prev_human_step_interval_ms = config.human_step_interval_ms;
        prev_human_step_jitter_ms = config.human_step_jitter_ms;
        prev_human_burst_min_ms = config.human_burst_min_ms;
        prev_human_burst_max_ms = config.human_burst_max_ms;
        prev_human_curve_strength = config.human_curve_strength;
        prev_human_overshoot_probability = config.human_overshoot_probability;
        prev_human_overshoot_ratio = config.human_overshoot_ratio;

        globalMouseThread->updateConfig(
            config.detection_resolution,
            config.fovX,
            config.fovY,
            config.minSpeedMultiplier,
            config.maxSpeedMultiplier,
            config.predictionInterval,
            config.auto_shoot,
            config.bScope_multiplier,
            config.auto_shoot_delay_index,
            config.auto_shoot_first_delay_ms,
            config.auto_shoot_hold_ms,
            config.auto_shoot_interval_ms,
            config.auto_quick_stop);

        OverlayConfig_MarkDirty();
    }

    if (prev_auto_shoot != config.auto_shoot ||
        prev_bScope_multiplier != config.bScope_multiplier ||
        prev_auto_shoot_delay_index != config.auto_shoot_delay_index ||
        prev_auto_shoot_first_delay_ms != config.auto_shoot_first_delay_ms ||
        prev_auto_shoot_hold_ms != config.auto_shoot_hold_ms ||
        prev_auto_shoot_interval_ms != config.auto_shoot_interval_ms ||
        prev_auto_quick_stop != config.auto_quick_stop)
    {
        prev_auto_shoot = config.auto_shoot;
        prev_bScope_multiplier = config.bScope_multiplier;
        prev_auto_shoot_delay_index = config.auto_shoot_delay_index;
        prev_auto_shoot_first_delay_ms = config.auto_shoot_first_delay_ms;
        prev_auto_shoot_hold_ms = config.auto_shoot_hold_ms;
        prev_auto_shoot_interval_ms = config.auto_shoot_interval_ms;
        prev_auto_quick_stop = config.auto_quick_stop;

        globalMouseThread->updateConfig(
            config.detection_resolution,
            config.fovX,
            config.fovY,
            config.minSpeedMultiplier,
            config.maxSpeedMultiplier,
            config.predictionInterval,
            config.auto_shoot,
            config.bScope_multiplier,
            config.auto_shoot_delay_index,
            config.auto_shoot_first_delay_ms,
            config.auto_shoot_hold_ms,
            config.auto_shoot_interval_ms,
            config.auto_quick_stop);

        OverlayConfig_MarkDirty();
    }
}
