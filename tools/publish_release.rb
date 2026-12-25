#!/usr/bin/env ruby
# frozen_string_literal: true

# Publish firmware: the image to GitHub Releases, then its manifest to
# updates.controller.lysn.bar. Needs the ESP-IDF environment, gh and cf.
#
#   tools/publish_release.rb build      build into release/VERSION
#   tools/publish_release.rb publish    upload it, then announce it

require 'digest'
require 'fileutils'
require 'json'
require 'open3'
require 'tempfile'

REPO = 'timcase/lysn-controller'
BOARD = 'waveshare-4.3b'
SITE = 'https://updates.controller.lysn.bar'

root = File.expand_path('..', __dir__)
Dir.chdir(root)
version = File.read('version.txt').strip
tag = "v#{version}"
out = "release/#{version}"
build = 'release/build'
base = "https://github.com/#{REPO}/releases/download/#{tag}"

def run(*command, **options)
  system(*command, **options) || abort("Failed: #{command.join(' ')}")
end

def capture(*command)
  text, status = Open3.capture2(*command)
  abort "Failed: #{command.join(' ')}" unless status.success?
  text.strip
end

# What is released must be what is committed
def require_clean
  return if capture('git', 'status', '--porcelain').empty?

  abort 'Refusing: commit your changes first'
end

def download(url)
  Tempfile.create('download') do |file|
    run('curl', '-fsSL', '-o', file.path, url)
    File.binread(file.path)
  end
end

case ARGV
when ['build']
  require_clean
  FileUtils.rm_rf([build, out])
  FileUtils.mkdir_p(build)
  sdkconfig = "#{build}/sdkconfig"
  kept = File.readlines('sdkconfig')
             .grep_v(/CONFIG_LYSN_NO_COMPILED_CREDENTIALS/)
  File.write(sdkconfig,
             "#{kept.join}CONFIG_LYSN_NO_COMPILED_CREDENTIALS=y\n")
  run('idf.py', '-B', build, '-D', "SDKCONFIG=#{sdkconfig}", 'build')
  run('tools/make_release.rb', build, sdkconfig, base, out)
  File.write("#{out}/commit", capture('git', 'rev-parse', 'HEAD'))
  puts "Test this image, then run: tools/publish_release.rb publish"
when ['publish']
  require_clean
  manifest = JSON.parse(File.read("#{out}/manifest.json"))
  commit = File.read("#{out}/commit")
  abort 'Build is from another commit' unless
    commit == capture('git', 'rev-parse', 'HEAD')
  abort 'Push this commit first' if
    capture('git', 'branch', '-r', '--contains', commit).empty?
  abort 'Manifest points elsewhere' unless
    manifest['url'].start_with?("#{base}/")

  image = "#{out}/#{File.basename(manifest['url'])}"
  # Fails if the release exists, so an image is never replaced
  run('gh', 'release', 'create', tag, image, '--repo', REPO,
      '--target', commit, '--title', tag, '--notes', "Firmware #{version}")
  abort 'Uploaded image differs' unless
    Digest::SHA256.hexdigest(download(manifest['url'])) == manifest['sha256']

  FileUtils.mkdir_p("updates/public/#{BOARD}")
  published = "updates/public/#{BOARD}/manifest.json"
  FileUtils.cp("#{out}/manifest.json", published)
  # Use the `cf auth login` session: an API token in the environment
  # would override it, and may not be allowed to deploy Workers
  run({ 'CLOUDFLARE_API_TOKEN' => nil },
      'cf', 'deploy', './public', chdir: 'updates')
  puts "Announced #{version} at #{SITE}/#{BOARD}/manifest.json"
  puts "Commit #{published} to record it."
else
  abort 'usage: publish_release.rb build|publish'
end
