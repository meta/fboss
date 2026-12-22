# FBOSS_DIR_PATH is the path to the fboss/ directory of an internal checkout;
# omit --platform to generate every platform
buck2 run @mode/opt fbcode//fboss/lib/asic_config_v3:gen -- \
  --fboss-root FBOSS_DIR_PATH --platform PLATFORM_NAME
