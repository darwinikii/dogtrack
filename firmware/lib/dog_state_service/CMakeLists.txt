idf_component_register(SRCS "dog_state_service.c"
                    INCLUDE_DIRS "include"
                    PRIV_REQUIRES gps_service imu_service)
