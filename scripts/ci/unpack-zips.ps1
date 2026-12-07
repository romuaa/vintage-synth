# The zip-smoke job on Windows (the step runs with shell: pwsh): unpack both zips of the platform
# (release/<prefix>-<version>-<zip>.zip), each into its own top-level folder of unpacked/.
# (macOS and Linux: unpack-zips.sh.)
#
# Environment: VERSION, ZIP (Windows).
foreach ($prefix in 'Exitium-Vintage-Synth', 'Exitium-B-Side') {
  Expand-Archive -Path "release/$prefix-$env:VERSION-$env:ZIP.zip" -DestinationPath unpacked
}
