package com.ffdimensions.recomp;

import android.content.ClipData;
import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * "Share" for a run's picture (src/host/shareout.c so_share_picture): the picture is copied to cache/shared, and only the app the player picks may
 * read that copy, for as long as Android's permission lasts. Not exported, read only, one flat folder, picture names only: no other file of the game
 * can be asked for. No permission in the manifest is needed.
 */
public class SharedPicture extends ContentProvider {

    private static final String FOLDER = "shared", TYPE = "image/png";

    private static boolean nameOk(String n) { return n != null && n.length() <= 80 && n.matches("[A-Za-z0-9][A-Za-z0-9_-]*\\.png"); }
    private static File folder(Context c) { return new File(c.getCacheDir(), FOLDER); }

    /** The system's share window for this picture; null when it cannot be shared. Only the newest copy is kept. */
    static Intent share(Context c, File picture) throws IOException {
        final String name = picture.getName();
        final File dir = folder(c);
        if (!nameOk(name) || !picture.isFile() || !(dir.isDirectory() || dir.mkdirs())) return null;
        final File copy = new File(dir, name), part = new File(dir, "part");
        try (InputStream in = new FileInputStream(picture); OutputStream out = new FileOutputStream(part)) {
            final byte[] b = new byte[65536];
            for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
        }
        if (!part.renameTo(copy)) return null;
        final File[] old = dir.listFiles();
        if (old != null) for (File f : old) if (!f.getName().equals(name)) f.delete();
        final Uri uri = new Uri.Builder().scheme("content").authority(c.getPackageName() + ".picture").appendPath(name).build();
        final Intent send = new Intent(Intent.ACTION_SEND).setType(TYPE).putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        send.setClipData(ClipData.newUri(c.getContentResolver(), name, uri));  // the share window hands the permission on through it, and shows a small picture
        return Intent.createChooser(send, null);
    }

    private File file(Uri uri) throws FileNotFoundException {
        final Context c = getContext();
        if (c == null || uri == null || uri.getPathSegments().size() != 1 || !nameOk(uri.getLastPathSegment())) throw new FileNotFoundException();
        final File f = new File(folder(c), uri.getLastPathSegment());
        if (!f.isFile()) throw new FileNotFoundException();
        return f;
    }

    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri uri) { return TYPE; }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(file(uri), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    /** Name and size, which mail and chat apps ask for. */
    @Override
    public Cursor query(Uri uri, String[] columns, String where, String[] args, String order) {
        final File f;
        try { f = file(uri); } catch (FileNotFoundException e) { return null; }
        if (columns == null) columns = new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        final Object[] row = new Object[columns.length];
        for (int i = 0; i < columns.length; i++) row[i] = OpenableColumns.DISPLAY_NAME.equals(columns[i]) ? f.getName() : OpenableColumns.SIZE.equals(columns[i]) ? (Object) f.length() : null;
        final MatrixCursor m = new MatrixCursor(columns, 1);
        m.addRow(row);
        return m;
    }

    @Override public Uri insert(Uri uri, ContentValues v) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri uri, String where, String[] args) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri uri, ContentValues v, String where, String[] args) { throw new UnsupportedOperationException(); }
}
