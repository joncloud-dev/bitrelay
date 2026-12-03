# Backups

The server stores all classroom data in PocketBase's SQLite database under `pb_data/`.

**Docker Compose:** back up the `pb_data` named volume on a schedule, for example:

```bash
docker compose -f deploy/docker-compose.yml run --rm classroom \
  tar czf - -C /pb_data . > bitrelay-pb_data-$(date +%Y%m%d).tar.gz
```

**Restore:** stop the container, replace the volume contents, start again.

Class **codes** are shown once at creation; they are not recoverable from the encrypted secret alone. Export class codes when you create them.