# Lock screen and login backgrounds

Ballpaper exports independent PNG images for lock screens and login greeters.
The exporter works without a running compositor, desktop shell or wallpaper
daemon. Noctalia and Umbriel are not required. The locker continues to own locking
and authentication; the display manager continues to own login sessions.

In **Displays → Lock & Login**, select your application
and merge the displayed settings into its configuration. Enable the corresponding
target after connecting it. Then right-click a Library item and choose
**Lock screen / login background…**. The two targets have independent selections.

Still images retain their saved Ballpaper image adjustments. Videos and animated
images use a static poster frame. These exports do not reproduce desktop transition
effects or video playback. The consuming application controls display placement
and fit. Changing an image does not restart a locker, greeter, or desktop session.
Running consumers may cache an image until their next launch.

## Lock screen

The stable image is `$XDG_STATE_HOME/ballpaper/backgrounds/lockscreen.png`, or
`~/.local/state/ballpaper/backgrounds/lockscreen.png` with the default XDG paths.
Ballpaper atomically replaces this file after decoding the new image successfully.
Deleting or moving the original image does not break the lock screen.

```sh
# Print settings using the actual path for this account.
ballpaperctl backgrounds setup swaylock
# Or: hyprlock, noctalia

# After connecting your locker:
ballpaperctl backgrounds enable lockscreen
ballpaperctl backgrounds set lockscreen /path/to/image.jpg
```

For swaylock, merge the generated `image=` line into the existing config. For
Hyprlock, set `path` in the existing background block, preserving authentication
widgets. For Noctalia, the optional setup snippet uses its `lockscreen.wallpaper`
setting and turns off desktop capture, which otherwise overrides the image.
Configuration snippets are printed for review; Ballpaper does not rewrite another
application's configuration or replace its authentication settings.

For a persistent locker that caches image paths, you can optionally configure a
refresh command. Ballpaper invokes the executable directly, without a shell.
A whole argument equal to `{image}` becomes a durable, content-addressed PNG
path; `{image:toml}` becomes that path quoted for a TOML string. New content gets
a new path so the consumer can invalidate its cache. For example, after connecting
Noctalia's locker as above:

```sh
ballpaperctl backgrounds refresh-command noctalia msg config-set lockscreen.wallpaper '{image:toml}'
# Clear the optional command:
ballpaperctl backgrounds refresh-command
```

The setup page also offers this optional Noctalia refresh command. Other lockers
can use their own documented reload command. Refresh applies to `set lockscreen`
and accepted lock-screen portal requests; plain `export` never runs it. A failed
command leaves the stable image unchanged, but any external command's own side
effects cannot be rolled back. Snapshots are retained so configured paths remain
valid; unused snapshots can be removed after the consumer no longer references
them. No refresh command or shell-specific service is required for file exports.

References: [swaylock](https://www.mankier.com/1/swaylock),
[Hyprlock](https://wiki.hypr.land/hypr-ecosystem/user/hyprlock/).

## Login greeter

Login images are published to **`/var/lib/ballpaper/greeter.png`**, readable before
any user logs in, including when homes are encrypted. This is a machine-wide
selection. A successful update replaces the previous image atomically.

```sh
ballpaperctl backgrounds setup regreet
# Or: sddm, noctalia-greeter

# After connecting your greeter:
ballpaperctl backgrounds enable greeter
ballpaperctl backgrounds set greeter /path/to/image.jpg
# Review and run the command printed in the result.
```

Install Ballpaper system-wide, with its `ballpaper-greeter-publish` executable
and `sudo`. Selecting **Set login background…** prepares the image and opens
**Run this in a terminal**. Choose **Copy command**, review it, then paste it into
your terminal and press Enter. `sudo` handles authentication there. Ballpaper
does not launch authentication, open a terminal, or handle passwords.

The command names the installed publisher and a saved snapshot of the image.
Preparing another image does not change what an earlier copied command publishes.
The UI and CLI report that the image is **prepared**, not published. Nothing
changes on the login screen until the command succeeds. You can return to the
prepared command from **Displays → Lock & Login** during the same app session.
No graphical authentication agent is required. The helper also continues to accept
manual `pkexec` invocation for systems that use Polkit.

The small publisher has exactly one destination. It checks source ownership,
regular-file type, PNG structure, dimensions and size; rejects symlink inputs and
unsafe destination permissions; and stages data before replacing the image.
Image decoding and adjustment happen in the unprivileged application. The helper
does not edit display-manager configuration, start services, or change sessions.

Adapters use existing image settings:

| Consumer | Setting |
| --- | --- |
| ReGreet | `[background] path` and `fit` in `regreet.toml` |
| SDDM | A `background` override in `theme.conf.user`, **if the selected theme supports it** |
| Noctalia Greeter | `[appearance.wallpaper] path` and `fill_mode` in `greeter.toml` |
| Other greeters | Their documented image-path setting, pointing at `/var/lib/ballpaper/greeter.png` |

For a Noctalia Greeter managed through NixOS, merge this into the existing module:

```nix
services.displayManager.noctalia-greeter.settings.appearance.wallpaper = {
  path = "/var/lib/ballpaper/greeter.png";
  fill_mode = "crop";
};
```

This optional adapter pins the greeter's image independently of Noctalia's
appearance sync. Other greeters use the same published file. Do not configure a
greeter to read the private copy inside your home directory.

References: [ReGreet configuration](https://github.com/rharish101/ReGreet/blob/main/regreet.sample.toml),
[SDDM theme overrides](https://github.com/sddm/sddm/wiki/Theming),
[Noctalia Greeter configuration](https://docs.noctalia.dev/greeter/configuration/).

## Export, status and portal requests

```sh
ballpaperctl backgrounds status
ballpaperctl backgrounds export greeter /path/to/video.mp4
ballpaperctl backgrounds disable lockscreen
```

`export` creates the private PNG without publishing, requiring administrator
access, or requiring the target to be enabled. It reports `published: false`.
Use this to prepare an image or integrate another application. `set greeter`
returns `published: false`, `exported_image`, and a shell-quoted `command` for
manual execution; `set lockscreen` replaces the connected locker's image.

The Ballpaper XDG portal backend accepts `lockscreen` and `both` once the lock
screen target is enabled. It validates and prepares the lock image before changing
the desktop. Disabled targets, invalid images and cancelled confirmation dialogs
leave both unchanged. A combined request applies the desktop before publishing
the prepared lock image; it is not a cross-process atomic transaction. Runtime
failures return a portal error. Portal images do not inherit saved Ballpaper image
adjustments. Greeter backgrounds are a separate action because the XDG Wallpaper
portal does not define a greeter target.

Exports are explicit selections; they do not automatically follow desktop
rotations. No changes to other lockers or greeters are inferred from installed
packages. Actual consumer configuration is necessary before enabling a target.
