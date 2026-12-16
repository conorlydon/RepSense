idf_component_register(SRCS "main.c" "motion.c" "host.c" "timing.c" INCLUDE_DIRS "." REQUIRES esp_driver_i2c esp_driver_gpio esp_timer esp_http_server esp_wifi nvs_flash json)
# Embed the dashboard in the firmware so the ESP32 can serve it offline.
target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_LIST_DIR}/../../host/index.html" TEXT)