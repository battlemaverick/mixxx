AI-generated for this fork. Human review and DJ testing pending.

# Discover

Open **Discover** in the desktop library sidebar after scanning your music into Mixxx.
Typing searches the local collection and any catalog you open in this session.
Use **Refresh** after a library scan, a metadata change or a chart update.
Choose a region to match language or industry terms in the indexed metadata,
including filenames. Most played ranks by your own play counts.
Party picks uses party, dance, club, wedding, sangeet and EDM tags or keywords.
The first page contains up to 40 tracks. Initials stand in for missing art.

## Optional AI

Select OpenAI or Claude, enter a description, then press **Ask AI**.
Try “the Ram Charan song from Chirutha that sounds like yamaho”.
The selected provider receives the query and suggestion instructions on request.
The application sends no audio or library index. API calls may incur charges.
Keys come from OPENAI_API_KEY or ANTHROPIC_API_KEY or a masked session prompt.
Override gpt-4.1-mini or claude-sonnet-4-6 with MIXXX_OPENAI_MODEL or
MIXXX_CLAUDE_MODEL using a model that supports structured output.
Suggestions can be wrong. Only matched library and catalog tracks can be dragged.

## Test download on drop

From the checkout run `python3 tools/discover_demo.py "/path/to/your.mp3"`
with an MP3 you may use. Keep it running. It serves that one file on loopback.
Click **Open catalog…**, press Cmd+Shift+G in the macOS file dialog and paste
the printed JSON path. Choose **Demo chart**, drag the track to an empty
deck waveform, and check that it loads paused. Stop the server with Ctrl+C.
The demo catalog is temporary. Audio remains in Downloads/Mixxx.
A new demo session has a new catalog path and therefore a separate cache.

## Supply your own catalog

Open a trusted local JSON file up to 16 MB. Use direct authorized MP3 links.
Catalog charts appear in the All tracks dropdown in supplied track order.
There is no bundled live chart subscription. Replace the JSON and refresh to update.
The sample URL is a placeholder.

```json
{
  "tracks": [{
    "id": "track-1", "versionId": "original-v1", "title": "Example",
    "artist": "Artist", "film": "Film", "language": "Telugu",
    "industry": "Tollywood", "genre": "Dance", "tags": ["party"],
    "aliases": ["Alternate spelling"], "bpm": 124,
    "art": "covers/example.jpg", "asset": "https://example.org/track.mp3"
  }],
  "charts": [{"label": "Trending Tollywood", "trackIds": ["track-1"]}]
}
```

Use distinct IDs for different recordings and change versionId when replacing audio.
The cache key uses catalog path, ID and version. Art paths are relative to the catalog.
Only HTTPS or loopback HTTP at 127.0.0.1 is accepted. Redirects are disabled.
One transfer per panel, 150 MB maximum, 15 seconds idle and 180 seconds overall.
The first load waits for download and decoder validation. Existing files are reused.
There is no YouTube conversion, playback streaming or automatic choice of a version.

## Manual checks before use

- Confirm local filtering, original versus remix, keyboard focus and artwork.
- Try a bad API key and change the query while waiting for a response.
- Verify a playing or occupied deck stays untouched. Load another track manually
  during a slow transfer and check that it stays loaded when the transfer finishes.
- Check cancellation, a malformed file, a second drop after ejecting, and playback
  on another deck during a transfer. Confirm the deck is paused on successful load.
- Run `mixxx-test --gtest_filter='DiscoverTest.*'` in a test-enabled build.

AI-generated for this fork. Human review and DJ testing pending.
