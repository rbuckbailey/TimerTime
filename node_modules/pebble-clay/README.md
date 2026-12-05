# Local Pebble Clay package

This package vendors the Clay 1.0.4 JavaScript bundle for the Gabbro and Emery
build targets. The upstream package does not declare Gabbro support. Clay is
used here only from PebbleKit JS; its shipped native archives are empty and it
has no platform-specific resources. The Gabbro archive and resource-ID header
are therefore compatible copies of the empty Emery equivalents.

The bundle is covered by the MIT license in `LICENSE`. When updating Clay,
verify that it remains JavaScript-only before reusing this Gabbro compatibility
metadata.
