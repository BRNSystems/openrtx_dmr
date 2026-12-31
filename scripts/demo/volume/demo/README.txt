Files of the demo, put here by "rtxctl.py demo-install".

Nothing in this folder is used by the radio. To try one, copy it to its place,
after a backup of the file that is there:

  waypoints.csv  /gps/waypoints.csv     GPS > 2
  repeaters.csv  /gps/repeaters.csv     GPS > 4. They do not exist
  otp.txt        /otp/keys.txt          More tools > One-time codes. The key is
                                        the published one of RFC 6238
  schedule.txt   /config/schedule.txt   More tools > Schedules
  channels.csv   /config/channels.csv   then "rtxctl.py config import channels".
                 WARNING: the import deletes all channels that are not in the
                 file, unless csv_merge=1 is set. The channels only receive.

manifest.txt lists what belongs to the demo. "rtxctl.py demo-remove" takes it
away again, but no file that you changed.
