cmake_minimum_required(VERSION 3.22)

idf_component_register(SRCS
                        "savestate.c"
                        "ss_link.c"
                        "ss_flash.c"
                    INCLUDE_DIRS
                        "."
                    PRIV_REQUIRES esp_driver_spi esp_partition spi_flash esp_timer console log)
