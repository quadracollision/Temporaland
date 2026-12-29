$nyquist plug-in
$version 4
$type tool
$name "Import at Cursor"
$author "Jacob Pereira"
$release 1.0.0
$copyright "GNU General Public License v2.0 or later"
$debugbutton false
$control FILEPATH "Audio file" file "Browse" "/srv/audacity-studio/exports/" "Audio files|*.wav;*.WAV;*.flac;*.FLAC;*.mp3;*.MP3;*.aif;*.AIF;*.aiff;*.AIFF;*.ogg;*.OGG" "open,exists"

(defun importable-path-p (path)
  (dotimes (i (length path))
    (when (member (char-code (char path i)) '(10 13 34 92))
      (return-from importable-path-p nil)))
  (dolist (extension '(".wav" ".flac" ".mp3" ".aif" ".aiff" ".ogg"))
    (let ((suffix (- (length path) (length extension))))
      (when (and (> suffix 0) (string-equal extension (subseq path suffix)))
        (return-from importable-path-p t))))
  nil)

(defun run-import-at-cursor (path)
  (let ((cursor (get '*selection* 'start))
        (old-track-count (length (aud-get-info "tracks"))))
    (cond
      ((not (numberp cursor)) "Set the Audacity cursor before importing.")
      ((not (importable-path-p path))
       "Choose an audio file with a supported extension and a filename without quotes or backslashes.")
      ((not (cdr (aud-do (format nil "Import2: Filename=~s" path))))
       "Audacity could not import this audio file.")
      (t
       (let* ((tracks (aud-get-info "tracks"))
              (new-track (nth old-track-count tracks)))
         (cond
           ((or (not (= (length tracks) (+ old-track-count 1))) (not new-track))
            "The audio was imported. Move it to the cursor manually to finish.")
           (t
            (let* ((start (second (assoc 'start new-track)))
                   (end (second (assoc 'end new-track)))
                   (middle (/ (+ start end) 2.0)))
              (if (and (cdr (aud-do (format nil "SelectTracks: Track=~a TrackCount=1 Mode=Set"
                                            old-track-count)))
                       (or (= start cursor)
                           (cdr (aud-do (format nil "SetClip: At=~a Start=~a" middle cursor)))))
                  ""
                  "The audio was imported. Move it to the cursor manually to finish.")))))))))

(run-import-at-cursor FILEPATH)
