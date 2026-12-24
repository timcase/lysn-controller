#!/usr/bin/env ruby
# frozen_string_literal: true

# Turn a release build into a publishable image and manifest, refusing
# builds that could leak credentials or trust a test authority.
#
#   tools/make_release.rb BUILD_DIR SDKCONFIG BASE_URL OUT_DIR

require 'digest'
require 'fileutils'
require 'json'

abort 'usage: make_release.rb BUILD SDKCONFIG BASE_URL OUT' \
  unless ARGV.size == 4
build, sdkconfig, base_url, out = ARGV
root = File.expand_path('..', __dir__)
abort 'BASE_URL must use https' unless base_url.start_with?('https://')

config = File.readlines(sdkconfig, chomp: true)
unless config.include?('CONFIG_LYSN_NO_COMPILED_CREDENTIALS=y')
  abort 'Refusing: build may contain compiled Wi-Fi credentials'
end
unless ENV['ALLOW_TEST']
  if config.include?('CONFIG_LYSN_OTA_TEST_HOOK=y')
    abort 'Refusing: test firmware'
  end
  # A board that installed it could only be updated again over USB
  unless config.grep(%r{\ACONFIG_LYSN_UPDATE_MANIFEST_URL="https://.}).any?
    abort 'Refusing: build has no update URL'
  end
end

description = JSON.parse(File.read("#{build}/project_description.json"))
version = description.fetch('project_version')
abort "Bad version #{version}" unless version.match?(/\A\d+\.\d+\.\d+\z/)

image = File.binread("#{build}/#{description.fetch('app_bin')}")

# Check the bytes too: a stale build could predate the setting
header = "#{root}/main/wifi_credentials.h"
if File.exist?(header)
  File.read(header).scan(/^#define\s+WIFI_\w+\s+"(.+)"/).flatten.each do |s|
    next if s.size < 6 || !image.include?(s.b)

    abort 'Refusing: a local Wi-Fi credential appears in the image'
  end
end

name = "lysn_controller-#{version}.bin"
schema = File.read("#{root}/main/settings.h")[
  /^#define SETTINGS_SCHEMA_VERSION (\d+)/, 1
]
manifest = {
  format: 1,
  project: 'lysn_controller',
  version: version,
  hardware: 'waveshare-esp32-s3-touch-lcd-4.3b',
  chip: 'esp32s3',
  url: "#{base_url.chomp('/')}/#{name}",
  size: image.bytesize,
  sha256: Digest::SHA256.hexdigest(image),
  settings_schema: Integer(schema)
}

FileUtils.mkdir_p(out)
File.binwrite("#{out}/#{name}", image)
File.write("#{out}/manifest.json", "#{JSON.pretty_generate(manifest)}\n")
puts "#{out}/#{name} (#{image.bytesize} bytes)"
