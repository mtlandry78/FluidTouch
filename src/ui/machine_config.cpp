#include "ui/machine_config.h"
#include "config.h"
#include <Preferences.h>
#include <Arduino.h>

// Static cache members
MachineConfig MachineConfigManager::cached_machines[MAX_MACHINES];
bool MachineConfigManager::cache_valid = false;

// Inch step lists are only stored when they differ from the defaults
static void loadInchSteps(Preferences &prefs, const String &key, char (&steps)[64], const char *fallback) {
    steps[0] = '\0';
    if (prefs.isKey(key.c_str())) prefs.getString(key.c_str(), steps, sizeof(steps));
    if (steps[0] == '\0') strcpy(steps, fallback);
}

static void saveInchSteps(Preferences &prefs, const String &key, const char *steps, const char *fallback) {
    if (strcmp(steps, fallback) != 0) prefs.putString(key.c_str(), steps);
    else if (prefs.isKey(key.c_str())) prefs.remove(key.c_str());
}

// Probe distances used to be whole millimeters. That key is still written, so
// an older version keeps working, and the exact value (1/16" is 1.5875 mm) has
// a key of its own. If the two don't agree, an older version saved last.
static float loadDistance(Preferences &prefs, const String &key, int fallback) {
    int whole = prefs.getInt(key.c_str(), fallback);
    String exact_key = key + "_x";
    if (!prefs.isKey(exact_key.c_str())) return whole;
    float exact = prefs.getFloat(exact_key.c_str(), whole);
    return lroundf(exact) == whole ? exact : whole;
}

static void saveDistance(Preferences &prefs, const String &key, float mm) {
    prefs.putInt(key.c_str(), (int)lroundf(mm));
    String exact_key = key + "_x";
    if (mm != roundf(mm)) prefs.putFloat(exact_key.c_str(), mm);
    else if (prefs.isKey(exact_key.c_str())) prefs.remove(exact_key.c_str());
}

void MachineConfigManager::loadMachines(MachineConfig machines[MAX_MACHINES]) {
    // If cache is valid, copy from cache instead of reading NVS
    if (cache_valid) {
        Serial.println("MachineConfigManager: Using cached machines");
        memcpy(machines, cached_machines, sizeof(MachineConfig) * MAX_MACHINES);
        return;
    }
    
    Preferences prefs;
    prefs.begin(PREFS_NAMESPACE, true); // Read-only
    
    Serial.println("MachineConfigManager: Loading machines from NVS...");
    
    for (int i = 0; i < MAX_MACHINES; i++) {
        String prefix = "m" + String(i) + "_";
        
        machines[i].is_configured = prefs.getBool((prefix + "cfg").c_str(), false);
        
        Serial.printf("  Slot %d: is_configured = %d\n", i, machines[i].is_configured);
        
        if (machines[i].is_configured) {
            prefs.getString((prefix + "name").c_str(), machines[i].name, sizeof(machines[i].name));
            machines[i].connection_type = (ConnectionType)prefs.getUChar((prefix + "type").c_str(), CONN_WIFI);
            prefs.getString((prefix + "ssid").c_str(), machines[i].ssid, sizeof(machines[i].ssid));
            prefs.getString((prefix + "pwd").c_str(), machines[i].password, sizeof(machines[i].password));
            prefs.getString((prefix + "url").c_str(), machines[i].fluidnc_url, sizeof(machines[i].fluidnc_url));
            machines[i].websocket_port = prefs.getUShort((prefix + "port").c_str(), 80);
            machines[i].uart_baud_rate = prefs.getUInt((prefix + "baud").c_str(), 115200);
            String espnowKey = prefix + "enow";
            if (prefs.getBytesLength(espnowKey.c_str()) == sizeof(EspNowPairing)) {
                prefs.getBytes(espnowKey.c_str(), &machines[i].espnow_pairing, sizeof(EspNowPairing));
            } else {
                memset(&machines[i].espnow_pairing, 0, sizeof(EspNowPairing));
            }

            Serial.printf("    Name: %s, URL: %s:%d\n", machines[i].name, machines[i].fluidnc_url, machines[i].websocket_port);
            
            // Load jog settings (with defaults if not present)
            machines[i].jog_xy_step = prefs.getFloat((prefix + "jxy_st").c_str(), 10.0f);
            machines[i].jog_z_step = prefs.getFloat((prefix + "jz_st").c_str(), 1.0f);
            machines[i].jog_a_step = prefs.getFloat((prefix + "ja_st").c_str(), 1.0f);
            machines[i].jog_xy_feed = prefs.getInt((prefix + "jxy_fd").c_str(), 3000);
            machines[i].jog_z_feed = prefs.getInt((prefix + "jz_fd").c_str(), 1000);
            machines[i].jog_a_feed = prefs.getInt((prefix + "ja_fd").c_str(), 1000);
            machines[i].jog_max_xy_feed = prefs.getInt((prefix + "jxy_mx").c_str(), 3000);
            machines[i].jog_max_z_feed = prefs.getInt((prefix + "jz_mx").c_str(), 1000);
            machines[i].jog_max_a_feed = prefs.getInt((prefix + "ja_mx").c_str(), 1000);
            prefs.getString((prefix + "jxy_sts").c_str(), machines[i].jog_xy_steps, sizeof(machines[i].jog_xy_steps));
            prefs.getString((prefix + "jz_sts").c_str(), machines[i].jog_z_steps, sizeof(machines[i].jog_z_steps));
            prefs.getString((prefix + "ja_sts").c_str(), machines[i].jog_a_steps, sizeof(machines[i].jog_a_steps));
            // If step values are empty, set defaults
            if (strlen(machines[i].jog_xy_steps) == 0) strcpy(machines[i].jog_xy_steps, "100,50,10,1,0.1");
            if (strlen(machines[i].jog_z_steps) == 0) strcpy(machines[i].jog_z_steps, "50,25,10,1,0.1");
            if (strlen(machines[i].jog_a_steps) == 0) strcpy(machines[i].jog_a_steps, "50,25,10,1,0.1");
            loadInchSteps(prefs, prefix + "jxy_sti", machines[i].jog_xy_steps_in, DEFAULT_XY_STEPS_IN);
            loadInchSteps(prefs, prefix + "jz_sti", machines[i].jog_z_steps_in, DEFAULT_Z_STEPS_IN);
            
            // Load probe settings (with defaults if not present)
            machines[i].probe_feed_rate = prefs.getInt((prefix + "p_feed").c_str(), 100);
            machines[i].probe_max_distance = loadDistance(prefs, prefix + "p_dist", 10);
            machines[i].probe_retract = loadDistance(prefs, prefix + "p_ret", 2);
            machines[i].probe_thickness = prefs.getFloat((prefix + "p_thick").c_str(), 0.0f);

            // Load axis configuration
            machines[i].axis_x_enabled = prefs.getBool((prefix + "x_en").c_str(), true);
            machines[i].axis_y_enabled = prefs.getBool((prefix + "y_en").c_str(), true);
            machines[i].axis_z_enabled = prefs.getBool((prefix + "z_en").c_str(), true);
            machines[i].axis_a_enabled = prefs.getBool((prefix + "a_en").c_str(), false);

            machines[i].router_output = prefs.getInt((prefix + "rtr_out").c_str(), -1);
        }
    }
    
    prefs.end();
    Serial.println("MachineConfigManager: Load complete");
    
    // Cache the loaded data
    memcpy(cached_machines, machines, sizeof(MachineConfig) * MAX_MACHINES);
    cache_valid = true;
}

void MachineConfigManager::reloadMachines() {
    Serial.println("MachineConfigManager: Clearing cache, forcing reload");
    cache_valid = false;
}

void MachineConfigManager::saveMachines(const MachineConfig machines[MAX_MACHINES]) {
    Preferences prefs;
    prefs.begin(PREFS_NAMESPACE, false); // Read-write
    
    for (int i = 0; i < MAX_MACHINES; i++) {
        String prefix = "m" + String(i) + "_";
        
        prefs.putBool((prefix + "cfg").c_str(), machines[i].is_configured);
        
        if (machines[i].is_configured) {
            prefs.putString((prefix + "name").c_str(), machines[i].name);
            prefs.putUChar((prefix + "type").c_str(), (uint8_t)machines[i].connection_type);
            prefs.putString((prefix + "ssid").c_str(), machines[i].ssid);
            prefs.putString((prefix + "pwd").c_str(), machines[i].password);
            prefs.putString((prefix + "url").c_str(), machines[i].fluidnc_url);
            prefs.putUShort((prefix + "port").c_str(), machines[i].websocket_port);
            prefs.putUInt((prefix + "baud").c_str(), machines[i].uart_baud_rate);
            if (espnowIsPaired(machines[i].espnow_pairing)) {
                prefs.putBytes((prefix + "enow").c_str(), &machines[i].espnow_pairing, sizeof(EspNowPairing));
            } else if (prefs.isKey((prefix + "enow").c_str())) {
                prefs.remove((prefix + "enow").c_str());
            }

            // Save jog settings
            prefs.putFloat((prefix + "jxy_st").c_str(), machines[i].jog_xy_step);
            prefs.putFloat((prefix + "jz_st").c_str(), machines[i].jog_z_step);
            prefs.putFloat((prefix + "ja_st").c_str(), machines[i].jog_a_step);
            prefs.putInt((prefix + "jxy_fd").c_str(), machines[i].jog_xy_feed);
            prefs.putInt((prefix + "jz_fd").c_str(), machines[i].jog_z_feed);
            prefs.putInt((prefix + "ja_fd").c_str(), machines[i].jog_a_feed);
            prefs.putInt((prefix + "jxy_mx").c_str(), machines[i].jog_max_xy_feed);
            prefs.putInt((prefix + "jz_mx").c_str(), machines[i].jog_max_z_feed);
            prefs.putInt((prefix + "ja_mx").c_str(), machines[i].jog_max_a_feed);
            prefs.putString((prefix + "jxy_sts").c_str(), machines[i].jog_xy_steps);
            prefs.putString((prefix + "jz_sts").c_str(), machines[i].jog_z_steps);
            prefs.putString((prefix + "ja_sts").c_str(), machines[i].jog_a_steps);
            saveInchSteps(prefs, prefix + "jxy_sti", machines[i].jog_xy_steps_in, DEFAULT_XY_STEPS_IN);
            saveInchSteps(prefs, prefix + "jz_sti", machines[i].jog_z_steps_in, DEFAULT_Z_STEPS_IN);
            
            // Save probe settings
            prefs.putInt((prefix + "p_feed").c_str(), machines[i].probe_feed_rate);
            saveDistance(prefs, prefix + "p_dist", machines[i].probe_max_distance);
            saveDistance(prefs, prefix + "p_ret", machines[i].probe_retract);
            prefs.putFloat((prefix + "p_thick").c_str(), machines[i].probe_thickness);

            // Save axis configuration
            prefs.putBool((prefix + "x_en").c_str(), machines[i].axis_x_enabled);
            prefs.putBool((prefix + "y_en").c_str(), machines[i].axis_y_enabled);
            prefs.putBool((prefix + "z_en").c_str(), machines[i].axis_z_enabled);
            prefs.putBool((prefix + "a_en").c_str(), machines[i].axis_a_enabled);

            prefs.putInt((prefix + "rtr_out").c_str(), machines[i].router_output);
        }
    }
    
    prefs.end();
    
    // Invalidate cache since machines were modified
    cache_valid = false;
}

bool MachineConfigManager::getMachine(int index, MachineConfig &config) {
    if (index < 0 || index >= MAX_MACHINES) return false;
    
    MachineConfig machines[MAX_MACHINES];
    loadMachines(machines);
    
    if (machines[index].is_configured) {
        config = machines[index];
        return true;
    }
    return false;
}

bool MachineConfigManager::saveMachine(int index, const MachineConfig &config) {
    if (index < 0 || index >= MAX_MACHINES) return false;
    
    MachineConfig machines[MAX_MACHINES];
    loadMachines(machines);
    
    machines[index] = config;
    machines[index].is_configured = true;
    
    saveMachines(machines);
    return true;
}

bool MachineConfigManager::deleteMachine(int index) {
    if (index < 0 || index >= MAX_MACHINES) return false;
    
    MachineConfig machines[MAX_MACHINES];
    loadMachines(machines);
    
    machines[index] = MachineConfig(); // Reset to defaults
    machines[index].is_configured = false;
    
    saveMachines(machines);
    return true;
}

int MachineConfigManager::getSelectedMachineIndex() {
    Preferences prefs;
    prefs.begin(PREFS_NAMESPACE, true);
    int index = prefs.getInt("sel_machine", -1);
    prefs.end();
    return index;
}

void MachineConfigManager::setSelectedMachineIndex(int index) {
    Preferences prefs;
    prefs.begin(PREFS_NAMESPACE, false);
    prefs.putInt("sel_machine", index);
    prefs.end();
}

bool MachineConfigManager::getSelectedMachine(MachineConfig &config) {
    int index = getSelectedMachineIndex();
    if (index >= 0 && index < MAX_MACHINES) {
        return getMachine(index, config);
    }
    return false;
}

bool MachineConfigManager::hasConfiguredMachines() {
    MachineConfig machines[MAX_MACHINES];
    loadMachines(machines);
    
    for (int i = 0; i < MAX_MACHINES; i++) {
        if (machines[i].is_configured) {
            return true;
        }
    }
    return false;
}
