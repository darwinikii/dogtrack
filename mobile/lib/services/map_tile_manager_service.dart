import 'package:flutter_map/flutter_map.dart';
import 'offline_map_service.dart';
import '../models/map_provider.dart';

class MapTileManagerService {
  static const String userAgent = 'com.example.esp32_dogtrack_ui';

  static TileLayer getTileLayer({
    required MapProvider provider,
    List<String> additionalStores = const [],
    bool useCache = true,
  }) {
    return TileLayer(
      urlTemplate: provider.urlTemplate,
      subdomains: provider.subdomains,
      userAgentPackageName: userAgent,
      keepBuffer: 5,
      tileDisplay: TileDisplay.instantaneous(),
      tileProvider: useCache 
          ? OfflineMapService.instance.getTileProvider(additionalStores)
          : NetworkTileProvider(),
    );
  }
}
