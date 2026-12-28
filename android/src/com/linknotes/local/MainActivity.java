package com.linknotes.local;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.MediaStore;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import org.json.JSONObject;
import java.util.Locale;
import android.webkit.JavascriptInterface;
import android.webkit.ValueCallback;
import android.Manifest;
import android.content.pm.PackageManager;
import android.webkit.PermissionRequest;
import android.webkit.WebChromeClient;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Toast;

import java.io.File;
import java.io.FileInputStream;
import java.io.OutputStream;

public final class MainActivity extends Activity {
    private static final String HOME_URL = "http://127.0.0.1:" + LocalServer.HTTP_PORT + "/";
    private static final int FILE_CHOOSER_REQ = 42;
    private static final int MIC_REQ = 43;
    private PermissionRequest pendingMic;
    private WebView webView;
    private int loadRetries;
    private ValueCallback<Uri[]> filePathCallback;
    private TextToSpeech tts;
    private volatile boolean ttsReady = false;

    private void dispatchTtsEvent(String type, String uttId, int start, int end) {
        if (uttId == null || !uttId.startsWith("vm_cap_")) return;
        runOnUiThread(() -> {
            if (webView == null) return;
            String js = "window.__onAndroidTtsEvent && window.__onAndroidTtsEvent("
                    + JSONObject.quote(type) + ","
                    + JSONObject.quote(uttId) + ","
                    + start + "," + end + ");";
            webView.evaluateJavascript(js, null);
        });
    }

    private final class AndroidBridge {
        @JavascriptInterface
        public void speak(String text) {
            if (text == null || text.trim().isEmpty()) return;
            runOnUiThread(() -> {
                if (tts != null && ttsReady) {
                    tts.setLanguage(Locale.US);
                    tts.setPitch(1.0f);
                    tts.setSpeechRate(1.05f);
                    tts.speak(text, TextToSpeech.QUEUE_FLUSH, null, "zn_gps");
                }
            });
        }

        @JavascriptInterface
        public void speakCaption(String text, String langTag, float pitch, float rate, String uttId) {
            if (text == null || text.trim().isEmpty()) return;
            String cleanId = (uttId == null ? "0" : uttId).replaceAll("[^a-zA-Z0-9_-]", "");
            if (cleanId.isEmpty()) cleanId = "0";
            final String fullUttId = "vm_cap_" + cleanId;
            runOnUiThread(() -> {
                if (tts == null || !ttsReady) {
                    dispatchTtsEvent("error", fullUttId, 0, 0);
                    return;
                }
                Locale loc = (langTag != null && !langTag.trim().isEmpty() && !"auto".equalsIgnoreCase(langTag.trim()))
                        ? Locale.forLanguageTag(langTag.trim())
                        : Locale.getDefault();
                if (tts.isLanguageAvailable(loc) < TextToSpeech.LANG_AVAILABLE) {
                    loc = Locale.getDefault();
                }
                tts.setLanguage(loc);
                tts.setPitch(Math.max(0.5f, Math.min(2.0f, pitch)));
                tts.setSpeechRate(Math.max(0.5f, Math.min(2.0f, rate)));
                tts.speak(text, TextToSpeech.QUEUE_FLUSH, null, fullUttId);
            });
        }

        @JavascriptInterface
        public void stopSpeaking() {
            runOnUiThread(() -> {
                if (tts != null && ttsReady) tts.stop();
            });
        }

        @JavascriptInterface
        public void openPhotoInGallery(String photoId) {
            if (photoId == null) return;
            String clean = photoId.replaceAll("[^a-zA-Z0-9_-]", "");
            if (clean.isEmpty()) return;
            runOnUiThread(() -> {
                try {
                    File photosDir = new File(getFilesDir(), "data/photos");
                    File jpg = new File(photosDir, clean + ".jpg");
                    File png = new File(photosDir, clean + ".png");
                    File src = jpg.isFile() ? jpg : (png.isFile() ? png : null);
                    if (src == null) {
                        Toast.makeText(MainActivity.this, "Photo file not found", Toast.LENGTH_SHORT).show();
                        return;
                    }
                    String mime = src.getName().endsWith(".png") ? "image/png" : "image/jpeg";
                    String dispName = "LinkNotes_" + src.getName();

                    ContentResolver cr = getContentResolver();
                    ContentValues cv = new ContentValues();
                    cv.put(MediaStore.Images.Media.DISPLAY_NAME, dispName);
                    cv.put(MediaStore.Images.Media.MIME_TYPE, mime);
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                        cv.put(MediaStore.Images.Media.RELATIVE_PATH, Environment.DIRECTORY_PICTURES + "/LinkNotes");
                        cv.put(MediaStore.Images.Media.IS_PENDING, 1);
                    }
                    Uri uri = cr.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, cv);
                    if (uri == null) throw new IllegalStateException("MediaStore insert failed");

                    try (FileInputStream in = new FileInputStream(src);
                         OutputStream out = cr.openOutputStream(uri)) {
                        if (out == null) throw new IllegalStateException("Cannot open output stream");
                        byte[] buf = new byte[16384];
                        int r;
                        while ((r = in.read(buf)) > 0) out.write(buf, 0, r);
                    }
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                        ContentValues done = new ContentValues();
                        done.put(MediaStore.Images.Media.IS_PENDING, 0);
                        cr.update(uri, done, null, null);
                    }

                    Intent viewIntent = new Intent(Intent.ACTION_VIEW);
                    viewIntent.setDataAndType(uri, mime);
                    viewIntent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    startActivity(viewIntent);
                } catch (Exception e) {
                    Toast.makeText(MainActivity.this, "Could not open gallery: " + e.getMessage(), Toast.LENGTH_SHORT).show();
                }
            });
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        BridgeService.ensureStarted(this);
        tts = new TextToSpeech(this, status -> {
            if (status == TextToSpeech.SUCCESS) {
                tts.setLanguage(Locale.US);
                tts.setSpeechRate(1.05f);
                tts.setOnUtteranceProgressListener(new UtteranceProgressListener() {
                    @Override
                    public void onStart(String utteranceId) {
                        dispatchTtsEvent("start", utteranceId, 0, 0);
                    }

                    @Override
                    public void onRangeStart(String utteranceId, int start, int end, int frame) {
                        dispatchTtsEvent("range", utteranceId, start, end);
                    }

                    @Override
                    public void onDone(String utteranceId) {
                        dispatchTtsEvent("end", utteranceId, 0, 0);
                    }

                    @Override
                    public void onStop(String utteranceId, boolean interrupted) {
                        dispatchTtsEvent("stop", utteranceId, 0, 0);
                    }

                    @Override
                    @Deprecated
                    public void onError(String utteranceId) {
                        dispatchTtsEvent("error", utteranceId, 0, 0);
                    }

                    @Override
                    public void onError(String utteranceId, int errorCode) {
                        dispatchTtsEvent("error", utteranceId, 0, 0);
                    }
                });
                ttsReady = true;
            }
        });
        Intent svc = new Intent(this, BridgeService.class);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            startForegroundService(svc);
        } else {
            startService(svc);
        }

        webView = new WebView(this);
        webView.setBackgroundColor(0xFF0B1116);
        WebSettings ws = webView.getSettings();
        ws.setJavaScriptEnabled(true);
        ws.setDomStorageEnabled(true);
        ws.setDatabaseEnabled(true);
        ws.setAllowFileAccess(false); // everything comes from the local server
        ws.setMediaPlaybackRequiresUserGesture(false);
        ws.setMixedContentMode(WebSettings.MIXED_CONTENT_COMPATIBILITY_MODE);
        webView.addJavascriptInterface(new AndroidBridge(), "AndroidBridge");

        webView.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, android.webkit.WebResourceRequest request) {
                Uri u = request.getUrl();
                if (u != null && !"127.0.0.1".equals(u.getHost()) && !"localhost".equals(u.getHost())) {
                    try {
                        startActivity(new Intent(Intent.ACTION_VIEW, u));
                    } catch (Exception ignored) {}
                    return true; // never load another site here
                }
                return false;
            }

            // The page can ask before the server listens, right after the app starts.
            @Override
            public void onReceivedError(WebView view, android.webkit.WebResourceRequest request,
                                        android.webkit.WebResourceError error) {
                if (request.isForMainFrame() && ++loadRetries <= 20) {
                    view.postDelayed(() -> {
                        if (webView != null) webView.loadUrl(HOME_URL);
                    }, 500);
                }
            }
        });
        webView.setWebChromeClient(new WebChromeClient() {
            // Microphone for voice notes: only our own page, and only audio.
            @Override
            public void onPermissionRequest(PermissionRequest request) {
                runOnUiThread(() -> {
                    boolean audioOnly = request.getResources().length == 1
                            && PermissionRequest.RESOURCE_AUDIO_CAPTURE.equals(request.getResources()[0]);
                    if (!audioOnly || !"127.0.0.1".equals(request.getOrigin().getHost())) {
                        request.deny();
                    } else if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) {
                        request.grant(request.getResources());
                    } else {
                        if (pendingMic != null) pendingMic.deny();
                        pendingMic = request;
                        requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO}, MIC_REQ);
                    }
                });
            }

            @Override
            public void onPermissionRequestCanceled(PermissionRequest request) {
                if (request == pendingMic) pendingMic = null;
            }

            @Override
            public boolean onShowFileChooser(WebView view, ValueCallback<Uri[]> cb, FileChooserParams params) {
                if (filePathCallback != null) filePathCallback.onReceiveValue(null);
                filePathCallback = cb;
                try {
                    startActivityForResult(params.createIntent(), FILE_CHOOSER_REQ);
                    return true;
                } catch (Exception e) {
                    filePathCallback = null;
                    return false;
                }
            }
        });

        setContentView(webView);
        webView.loadUrl(HOME_URL);
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(requestCode, permissions, results);
        if (requestCode != MIC_REQ || pendingMic == null) return;
        PermissionRequest request = pendingMic;
        pendingMic = null;
        if (results.length > 0 && results[0] == PackageManager.PERMISSION_GRANTED) request.grant(request.getResources());
        else request.deny();
    }

    @Override
    protected void onDestroy() {
        if (tts != null) {
            tts.stop();
            tts.shutdown();
            tts = null;
            ttsReady = false;
        }
        if (webView != null) {
            ((android.view.ViewGroup) webView.getParent()).removeView(webView);
            webView.destroy();
            webView = null;
        }
        super.onDestroy();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == FILE_CHOOSER_REQ && filePathCallback != null) {
            Uri[] res = (resultCode == RESULT_OK && data != null && data.getData() != null)
                    ? new Uri[]{data.getData()}
                    : null;
            filePathCallback.onReceiveValue(res);
            filePathCallback = null;
        }
    }

    @Override
    public void onBackPressed() {
        if (webView != null) {
            webView.evaluateJavascript("window.__znHandleBack ? window.__znHandleBack() : false", val -> {
                if (!"true".equals(val)) {
                    runOnUiThread(() -> {
                        if (webView.canGoBack()) webView.goBack();
                        else MainActivity.super.onBackPressed();
                    });
                }
            });
        } else {
            super.onBackPressed();
        }
    }
}
