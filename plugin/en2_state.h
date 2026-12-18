/* En2Info shared state: the HMI plugin writes it, the full-screen HUD reads it.
 * Plain fixed-width fields only (same ARM EABI on both sides); /tmp is tmpfs. */
#ifndef EN2_INFO_STATE_H
#define EN2_INFO_STATE_H
#include <stdint.h>

#define EN2_STATE_PATH "/tmp/en2info.state"
#define EN2_STATE_MAGIC 0x454E3249u /* "EN2I" */
#define EN2_STATE_VERSION 3u

enum {
    EN2_V_RPM = 1u << 0,
    EN2_V_TORQUE = 1u << 1,
    EN2_V_COOLANT = 1u << 2,
    EN2_V_OIL = 1u << 3,
    EN2_V_PEDAL = 1u << 4,
    EN2_V_PEDAL_ECO = 1u << 5,
    EN2_V_GEAR = 1u << 6,
    EN2_V_SPEED = 1u << 7,
    EN2_V_SPEED_DISP = 1u << 8,
    EN2_V_ACCEL_LAT = 1u << 9,
    EN2_V_ACCEL_LON = 1u << 10,
    EN2_V_BRAKE = 1u << 11,
    EN2_V_STEER = 1u << 12,
    EN2_V_STEER_SPEED = 1u << 13,
    EN2_V_DSC = 1u << 14,
    EN2_V_STARTSTOP = 1u << 15,
    EN2_V_KEY = 1u << 16,
    EN2_V_TIME = 1u << 17,
    EN2_V_ENGINE_STATUS = 1u << 18,
    EN2_V_SHIFT = 1u << 19
};

/* Maxima are kept by the HMI plugin for the current ignition cycle, so they
 * keep growing while the HUD is closed. */
enum {
    EN2_MAX_WATER = 1u << 0,
    EN2_MAX_OIL = 1u << 1,
    EN2_MAX_POWER = 1u << 2,
    EN2_MAX_TORQUE = 1u << 3,
    EN2_MAX_RPM = 1u << 4,
    EN2_MAX_SPEED = 1u << 5,
    EN2_MAX_G = 1u << 6
};

typedef struct En2State {
    uint32_t magic;
    uint32_t version;
    uint32_t size;
    uint32_t seq;
    uint32_t valid_mask;
    int32_t rpm;
    int32_t torque;
    int32_t coolant;
    int32_t oil;
    int32_t pedal;
    int32_t pedal_eco;
    int32_t gear;
    int32_t speed_actual;
    int32_t speed_displayed;
    float accel_lat;
    float accel_lon;
    int32_t brake;
    float steer_angle;
    float steer_speed;
    int32_t dsc_active;
    int32_t start_stop_status;
    int32_t terminal_status;
    int32_t vehicle_condition;
    int32_t terminal_status_30b;
    int32_t engine_status;
    int32_t shift_indicator;
    int32_t time_year;
    int32_t time_month;
    int32_t time_date;
    int32_t time_hour;
    int32_t time_minute;
    int32_t time_second;
    int32_t time_weekday;
    uint32_t plugin_time;
    uint32_t max_valid;
    int32_t max_coolant;
    int32_t max_oil;
    int32_t max_power_ps;
    int32_t max_torque;
    int32_t max_rpm;
    int32_t max_speed;
    float max_g;
    float max_g_lat;
    float max_g_lon;
    uint32_t reserved[6];
} En2State;

#endif
