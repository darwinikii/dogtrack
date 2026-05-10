idf_component_register(SRCS "lora_service.c" "lora_e220.c"
                    INCLUDE_DIRS "include"
                    PRIV_REQUIRES driver nvs_flash)
