enum MapProvider {
  osm,
  openTopo,
  googleSatellite;

  String get displayName {
    switch (this) {
      case MapProvider.osm:
        return 'OpenStreetMap';
      case MapProvider.openTopo:
        return 'OpenTopoMap';
      case MapProvider.googleSatellite:
        return 'Google Satellite';
    }
  }

  String get urlTemplate {
    switch (this) {
      case MapProvider.osm:
        return 'https://tile.openstreetmap.org/{z}/{x}/{y}.png';
      case MapProvider.openTopo:
        return 'https://tile.opentopomap.org/{z}/{x}/{y}.png';
      case MapProvider.googleSatellite:
        return 'https://khms{s}.google.com.tr/kh/v=1010?x={x}&y={y}&z={z}';
    }
  }

  List<String> get subdomains {
    switch (this) {
      case MapProvider.osm:
        return const [];
      case MapProvider.openTopo:
        return const [];
      case MapProvider.googleSatellite:
        return const ['1', '2', '3'];
    }
  }
}
