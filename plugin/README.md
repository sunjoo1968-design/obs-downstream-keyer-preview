# Downstream Keyer for OBS Studio

Plugin for OBS Studio to add a Downstream Keyer dock.

Inspired by: https://github.com/obsproject/obs-studio/pull/4491/

# Download

https://obsproject.com/forum/resources/downstream-keyer.1254/

# Build
- Build OBS Studio: https://obsproject.com/wiki/Install-Instructions
- Check out this repository to UI/frontend-plugins/downstream-keyer
- Add `add_subdirectory(downstream-keyer)` to UI/frontend-plugins/CMakeLists.txt
- Rebuild OBS Studio

# Preview before take
For the main Downstream Keyer, enable Studio Mode and turn on **Preview before take**. Selecting a scene then changes OBS Preview without changing the Downstream Keyer output. Click **Take** to apply the selected scene to the Downstream Keyer using its configured transition. This option is unavailable while Tie is enabled and does not apply to additional views or canvases.

# Donations
https://www.paypal.me/exeldro
