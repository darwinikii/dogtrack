idf_component_register(SRCS "telemetry_service.c"
                    INCLUDE_DIRS "include"
                    REQUIRES "lora_service" "gps_service" "imu_service" "battery_service")
