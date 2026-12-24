#!/usr/bin/env ruby
# frozen_string_literal: true

# Build one isolated test image: the controller with the console update
# trigger, no compiled Wi-Fi credentials and, optionally, a startup fault.
#
#   test_apps/ota/build.rb DIR VERSION KEY CA [crash|hang|unhealthy]
#
# Needs the ESP-IDF environment. DIR keeps the build and its sdkconfig.
# LOCAL_CREDENTIALS=1 keeps the credentials, for an image flashed over USB to
# provision a board. Never serve or publish such an image.

require 'fileutils'

abort 'usage: build.rb DIR VERSION KEY CA [FAULT]' \
  unless [4, 5].include?(ARGV.size)
dir, version, key, ca, fault = ARGV
dir = File.expand_path(dir)
root = File.expand_path('../..', __dir__)
FileUtils.mkdir_p(dir)

settings = {
  'CONFIG_LYSN_NO_COMPILED_CREDENTIALS' => 'y',
  'CONFIG_LYSN_OTA_TEST_HOOK' => 'y',
  'CONFIG_LYSN_OTA_TEST_CA' => "\"#{File.expand_path(ca)}\"",
  'CONFIG_SECURE_BOOT_SIGNING_KEY' => "\"#{File.expand_path(key)}\"",
  'CONFIG_FREERTOS_USE_TRACE_FACILITY' => 'y',
  'CONFIG_LV_USE_SNAPSHOT' => 'y'
}
settings["CONFIG_LYSN_OTA_TEST_FAULT_#{fault.upcase}"] = 'y' if fault
if ENV['LOCAL_CREDENTIALS']
  settings['CONFIG_LYSN_NO_COMPILED_CREDENTIALS'] = 'n'
end

kept = File.readlines("#{root}/sdkconfig").reject do |line|
  name = line[/^(?:# )?(CONFIG_\w+)/, 1]
  settings.key?(name) || name&.start_with?('CONFIG_LYSN_OTA_TEST_FAULT')
end
File.write("#{dir}/sdkconfig",
           kept.join + settings.map { |k, v| "#{k}=#{v}\n" }.join)

exec('idf.py', '-C', root, '-B', "#{dir}/build",
     '-D', "SDKCONFIG=#{dir}/sdkconfig", '-D', "PROJECT_VER=#{version}",
     'build')
