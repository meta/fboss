# FBOSS_DIR_PATH is the path to the fboss/ directory of an internal checkout
buck2 run @mode/opt fbcode//fboss/lib/platform_mapping_v2:gen -- \
  --fboss-root FBOSS_DIR_PATH --platform-name PLATFORM_NAME
