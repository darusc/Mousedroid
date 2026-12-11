#include "settingsmanager.h"

#include "adb.hpp"

#include <chrono>
#include <wx/app.h>

SettingsManager::SettingsManager() : bAdbStarted(false)
{
    #ifdef _WIN32
        char buff[128] = { 0 };
        DWORD buffSize = sizeof(buff);

        LONG s2 = RegGetValueW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", L"Mousedroid", RRF_RT_REG_SZ, nullptr, &buff, &buffSize);
        
        settings["RUN_STARTUP"] = std::to_string((s2 == ERROR_SUCCESS));
    #endif

    LoadConfigs();
}

SettingsManager::~SettingsManager()
{
    StopADBWatchdog();
}

void SettingsManager::LoadConfigs()
{
    std::ifstream fin("config.ini");

    std::string line;
    while(std::getline(fin, line))
    {
        size_t pos = line.find('=');
        std::string setting = line.substr(0, pos);
        std::string value = line.substr(pos + 1);

        settings[setting] = value; 
    }

    fin.close();

    InputManager::MOVE_SENSITIVITY = std::atoi(settings["MOVE_SENSITIVITY"].c_str());
    InputManager::SCROLL_SENSITIVITY = std::atoi(settings["SCROLL_SENSITIVITY"].c_str());
}

void SettingsManager::SaveConfigs()
{
    std::ofstream fout("config.ini");
    for(auto &pair : settings)
    {
        fout << pair.first << "=" << pair.second << "\n";
    }
}

void SettingsManager::SetRunAtStartup(bool enabled)
{
    #ifdef _WIN32
        if(enabled)
        {
            std::string progPath = GetFilePath();
            LONG status = RegSetKeyValueA(HKEY_CURRENT_USER, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", "Mousedroid", REG_SZ, progPath.c_str(), (progPath.size() + 1) * sizeof(char));
        }
        else
            LONG status = RegDeleteKeyValueW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", L"Mousedroid");
    #endif 
}

void SettingsManager::SetMinimizeToTaskbar(bool enabled)
{
    settings["MINIMIZE_TASKBAR"] = std::to_string(enabled);
    SaveConfigs();
}

void SettingsManager::SetMoveSensitivity(int value)
{
    settings["MOVE_SENSITIVITY"] = std::to_string(value);
    InputManager::MOVE_SENSITIVITY = value;
    SaveConfigs();
}

void SettingsManager::SetScrollSensitivity(int value)
{
    settings["SCROLL_SENSITIVITY"] = std::to_string(value);
    InputManager::SCROLL_SENSITIVITY = value;
    SaveConfigs();
}

std::string SettingsManager::GetFilePath()
{
    #ifdef _WIN32
        char buffer[128] = {0};
        GetModuleFileNameA(NULL, buffer, 128);
        return std::string(buffer);
    #endif
}

bool SettingsManager::GetRunAtStartup()
{
    return settings["RUN_STARTUP"] == "1";
}

bool SettingsManager::GetMinToTaskbar()
{
    return settings["MINIMIZE_TASKBAR"] == "1";
}

int SettingsManager::GetMoveSensitivity()
{
    return std::atoi(settings["MOVE_SENSITIVITY"].c_str());
}

int SettingsManager::GetScrollSensitivity()
{
    return std::atoi(settings["SCROLL_SENSITIVITY"].c_str());
}

bool SettingsManager::ADBOnOff()
{   
    if(bAdbStarted)
        ADBOff();
    else
        ADBOn();

    return bAdbStarted;
}

void SettingsManager::ADBOn()
{
    int a;
    #ifdef _WIN32
        //a = system("adb reverse tcp:6969 tcp:6969");        
        bAdbStarted = adb::start(6969);
        if(bAdbStarted)
            StartADBWatchdog();
    #else
        a = system("./adb reverse tcp:6969 tcp:6969");
        if(a == 0)
        {
            LOG("ADB Server [PORT 6969] STARTED");
            bAdbStarted = true;
        }
        else
            LOG("ADB Server FAILED");
    #endif
}

void SettingsManager::ADBOff()
{
    if(bAdbStarted)
    {
        #ifdef _WIN32
            //int a = system("adb reverse --remove-all");
            StopADBWatchdog();
            adb::kill(6969);
        #else
            int a = system("./adb reverse --remove-all");
            LOG("ADB Server [PORT 6969] STOPPED");
        #endif
        bAdbStarted = false;
    }
}

bool SettingsManager::ADBState()
{
    return bAdbStarted;
}

void SettingsManager::StartADBWatchdog()
{
    #ifdef _WIN32
        StopADBWatchdog();
        adbWatchdogRunning = true;

        adbWatchdog = std::thread([this]() {
            const int port = 6969;
            bool tunnelLost = false;

            // The logger writes to the GUI, so log from the main thread.
            // Skip the message if ADB was turned off in the meantime, the
            // log window may already be gone at that point (app closing)
            auto log = [this](std::string message) {
                wxTheApp->CallAfter([this, message]() {
                    if(adbWatchdogRunning)
                        LOG(message);
                });
            };

            std::unique_lock<std::mutex> lock(adbWatchdogMutex);
            while(adbWatchdogRunning)
            {
                adbWatchdogCv.wait_for(lock, std::chrono::seconds(3), [this]() { return !adbWatchdogRunning; });
                if(!adbWatchdogRunning)
                    break;

                lock.unlock();
                if(!adb::isReversed(port))
                {
                    if(!tunnelLost)
                    {
                        tunnelLost = true;
                        log("[ADB:" + std::to_string(port) + "] Tunnel lost (device USB connection reset), restoring...");
                    }

                    if(adb::reverse(port))
                    {
                        tunnelLost = false;
                        log("[ADB:" + std::to_string(port) + "] Tunnel restored, reconnect from the phone");
                    }
                }
                else if(tunnelLost)
                {
                    tunnelLost = false;
                    log("[ADB:" + std::to_string(port) + "] Tunnel restored");
                }
                lock.lock();
            }
        });
    #endif
}

void SettingsManager::StopADBWatchdog()
{
    {
        std::lock_guard<std::mutex> lock(adbWatchdogMutex);
        adbWatchdogRunning = false;
    }
    adbWatchdogCv.notify_all();

    if(adbWatchdog.joinable())
        adbWatchdog.join();
}
