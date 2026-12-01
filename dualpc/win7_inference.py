"""CPU inference adapter for the separately packaged Win7 Python runtime."""
from pathlib import Path
import threading


def install_ocr_backend(engine_root):
    """Keep onnxocr's detection/recognition processing; replace its executor only."""
    from onnxocr.predict_base import PredictBase
    from onnxocr.onnx_paddleocr import ONNXPaddleOcr
    if getattr(PredictBase, '_okww_win7_backend', False):
        return
    import cv2
    import numpy as np

    models = Path(engine_root) / 'assets/ocr/ppocrv6-small'
    original_init = ONNXPaddleOcr.__init__

    def init(self, model_dir, use_openvino=True, use_npu=True, logger=None,
             force_static_shape=False, openvino_num_requests=1):
        self.model_dir = str(model_dir)
        self.is_openvino = False
        self.logger = logger
        self._dnn_lock = threading.Lock()
        # Reading bytes also supports Unicode installation paths on old Windows.
        self._dnn = cv2.dnn.readNetFromONNX(
            np.frombuffer(Path(model_dir).read_bytes(), dtype=np.uint8))
        self._dnn.setPreferableBackend(cv2.dnn.DNN_BACKEND_OPENCV)
        self._dnn_outputs = list(self._dnn.getUnconnectedOutLayersNames())

    def run(self, output_name, input_feed):
        if len(input_feed) != 1:
            raise ValueError('Win7 OCR requires one image tensor')
        image = np.ascontiguousarray(next(iter(input_feed.values())), dtype=np.float32)
        with self._dnn_lock:
            self._dnn.setInput(image)
            return [value.copy() for value in self._dnn.forward(self._dnn_outputs)]

    def init_ocr(self, logger=None, **kwargs):
        kwargs.update(use_openvino=False, use_npu=False, use_angle_cls=False,
                      det_model_dir=str(models / 'det/det.onnx'),
                      rec_model_dir=str(models / 'rec/rec.onnx'),
                      rec_char_dict_path=str(models / 'ppocrv6_dict.txt'))
        original_init(self, logger=logger, **kwargs)

    # TextDetector and TextRecognizer already inherit this shared base. Retain
    # their preprocessing, postprocessing and public API for workshop authors.
    PredictBase.__init__ = init
    PredictBase.run = run
    PredictBase.get_input_name = lambda self: ['input']
    PredictBase.get_output_name = lambda self: list(self._dnn_outputs)
    ONNXPaddleOcr.__init__ = init_ocr
    PredictBase._okww_win7_backend = True
