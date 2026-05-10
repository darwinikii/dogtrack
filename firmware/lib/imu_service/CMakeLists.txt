idf_component_register(SRCS "imu_service.c" "madgwick_ahrs.c"
                    INCLUDE_DIRS "include"
                    PRIV_REQUIRES driver nvs_flash)
