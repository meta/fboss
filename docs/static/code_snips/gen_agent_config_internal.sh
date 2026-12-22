# FBOSS_DIR_PATH is the path to the fboss/ directory of an internal checkout;
# omit --platform to generate every platform with a config_generation.json
buck2 run fbcode//fboss/cli/fboss2:fboss2 -- \
  config gen agent --fboss-root FBOSS_DIR_PATH --platform PLATFORM_NAME
buck2 run fbcode//fboss/cli/fboss2:fboss2 -- \
  config gen agent --fboss-root FBOSS_DIR_PATH --platform PLATFORM_NAME --verify
